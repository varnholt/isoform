#include "editor/printdialog.h"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <glm/common.hpp>
#include <map>
#include "editor/editorcontext.h"
#include "editor/scenecommands.h"
#include "gpu/volumesampler.h"

namespace
{
using printing::Part;
using Parts = std::vector<Part>;
using Materials = std::map<int, int>;

// The base look identifies the filament. Painted masks have no volume of their own.
void collectMaterials(const SceneObject& object, const NodeLibrary& library, std::vector<NodeInstance>& looks, Materials& labels)
{
   if (!object.visible || object.kind == SceneObject::Kind::Light)
   {
      return;
   }
   if (object.kind != SceneObject::Kind::Group)
   {
      NodeInstance look;
      for (const auto& layer : object.material)
      {
         if (layer.look.enabled)
         {
            look = layer.look;
            break;
         }
      }
      const auto found = std::find_if(
         looks.begin(), looks.end(), [&](const auto& other) { return other.type_id == look.type_id && other.values == look.values; }
      );
      labels[object.id] = static_cast<int>(found - looks.begin());
      if (found == looks.end())
      {
         looks.push_back(std::move(look));
      }
   }
   for (const auto& child : object.children)
   {
      const auto* op = library.find(child.operation.type_id);
      if (!op || op->mode == BooleanMode::Union)
      {
         collectMaterials(child, library, looks, labels);
      }
   }
}

Parts buildParts(
   const std::string& name,
   DistanceGrid grid,
   std::vector<float> ids,
   const Materials& labels,
   int count,
   const printing::Settings& settings
)
{
   Parts parts;
   if (ids.empty())
   {
      parts.push_back(printing::prepare(name, grid, settings));
      return parts;
   }
   // Partition inside samples by the same surface ownership used for picking.
   // Opposite signs of the same distance give adjacent materials a common interface.
   for (auto& id : ids)
   {
      const auto found = labels.find(static_cast<int>(id));
      id = found == labels.end() ? 0.0f : static_cast<float>(found->second);
   }
   const auto original = grid.values;
   for (int m = 0; m < count; ++m)
   {
      bool present = false;
      for (std::size_t i = 0; i < ids.size(); ++i)
      {
         const bool inside = ids[i] == m && original[i] < 0;
         present |= inside;
         grid.values[i] = inside ? original[i] : std::abs(original[i]);
      }
      if (present)
      {
         parts.push_back(printing::prepare(name + " / material " + std::to_string(m + 1), grid, settings));
      }
   }
   return parts;
}

bool samplePart(
   const Scene& scene,
   const NodeLibrary& library,
   VolumeSampler& sampler,
   const printing::Settings& settings,
   std::future<Parts>& work,
   std::string& error
)
{
   const auto& object = scene.root().children.front();
   auto code = generateSceneCode(scene, library, ParameterBinding::Live);
   if (!code.errors.empty() || !code.volume_object_ids.empty())
   {
      error = code.errors.empty() ? "Voxel objects are not supported." : code.errors.front();
      return false;
   }
   const auto search = scenecommands::searchBox(scene);
   const auto bounds = sampler.findBounds(code, search, error);
   if (!bounds)
   {
      if (error.empty())
      {
         error = "Empty or unbounded part. Check the cuts.";
      }
      return false;
   }
   DistanceGrid grid;
   grid.cell_size = settings.resolution;
   grid.origin = bounds->min - glm::vec3(2 * grid.cell_size);
   const auto cells = glm::ceil((bounds->max - bounds->min) / grid.cell_size) + glm::vec3(5);
   if (!(cells.x > 0 && cells.y > 0 && cells.z > 0 && cells.x * cells.y * cells.z <= 16000000.0f))
   {
      error = "Grid too large. Increase the sampling step.";
      return false;
   }
   grid.size = glm::ivec3(cells);
   if (!sampler.sample(code, grid, error))
   {
      return false;
   }
   std::vector<NodeInstance> looks;
   Materials labels;
   if (settings.split)
   {
      collectMaterials(object, library, looks, labels);
   }
   std::vector<float> ids;
   if (looks.size() > 1)
   {
      auto distances = std::move(grid.values);
      code.code += "\n#define map(p) (mapSurface(p).object_id)\n";
      if (!sampler.sample(code, grid, error))
      {
         return false;
      }
      ids = std::move(grid.values);
      grid.values = std::move(distances);
   }
   work = std::async(
      std::launch::async,
      buildParts,
      object.name,
      std::move(grid),
      std::move(ids),
      std::move(labels),
      static_cast<int>(looks.size()),
      settings
   );
   return true;
}
}  // namespace

bool PrintDialog::busy() const
{
   return _work.valid() || _next < _sources.size();
}

void PrintDialog::open(EditorContext& context)
{
   if (busy())
   {
      return;
   }
   _open = true;
   const auto path = context.document.path();
   auto folder = path.empty() ? std::filesystem::current_path() / "print" : path.parent_path() / path.stem();
   folder += "-parts";
   const auto text = folder.u8string();
   _folder.assign(text.begin(), text.end());
   begin(context);
}

void PrintDialog::begin(EditorContext& context)
{
   _cancel = false;
   _revision = context.document.revision();
   _next = 0;
   _parts.clear();
   _plate = _plates = 0;
   _sources = printing::sources(context.document.scene(), context.library);
   _status = _sources.empty() ? "No visible parts." : "";
}

void PrintDialog::step(EditorContext& context, VolumeSampler& sampler)
{
   if (_work.valid())
   {
      if (_work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
      {
         return;
      }
      auto result = _work.get();
      if (result.empty())
      {
         Part missing;
         missing.name = _sources[_next - 1].root().children.front().name;
         missing.error = "No printable material found.";
         result.push_back(std::move(missing));
      }
      for (auto& part : result)
      {
         _parts.push_back(std::move(part));
      }
   }
   if (_cancel)
   {
      _parts.clear();
      _sources.clear();
      _status = "Preparation cancelled.";
      return;
   }
   if (_next < _sources.size())
   {
      const auto& scene = _sources[_next++];
      Part failed;
      failed.name = scene.root().children.front().name;
      if (samplePart(scene, context.library, sampler, _settings, _work, failed.error))
      {
         return;
      }
      if (failed.error.empty())
      {
         failed.error = "Could not sample this part.";
      }
      _parts.push_back(std::move(failed));
   }
   if (!busy())
   {
      _plates = printing::arrange(_parts, _settings.bed);
      _sources.clear();
   }
}

void PrintDialog::preview()
{
   if (_plates > 0)
   {
      if (ImGui::Button("Previous") && _plate > 0)
      {
         --_plate;
      }
      ImGui::SameLine();
      ImGui::Text("Plate %d of %d", _plate + 1, _plates);
      ImGui::SameLine();
      if (ImGui::Button("Next") && _plate + 1 < _plates)
      {
         ++_plate;
      }
   }
   const auto available = ImGui::GetContentRegionAvail();
   const float side = std::max(100.0f, std::min({360.0f, available.x * 0.46f, available.y - 3.5f * ImGui::GetFrameHeightWithSpacing()}));
   const float scale = side / std::max(_settings.bed.x, _settings.bed.y);
   const auto pos = ImGui::GetCursorScreenPos();
   auto* draw = ImGui::GetWindowDrawList();
   const auto point = [&](glm::vec2 p) { return ImVec2(pos.x + p.x * scale, pos.y + (_settings.bed.y - p.y) * scale); };
   draw->AddRectFilled(pos, point({_settings.bed.x, 0}), IM_COL32(29, 35, 43, 255));
   for (float x = 10; x < _settings.bed.x; x += 10)
   {
      draw->AddLine(point({x, 0}), point({x, _settings.bed.y}), IM_COL32(56, 65, 75, 255));
   }
   for (float y = 10; y < _settings.bed.y; y += 10)
   {
      draw->AddLine(point({0, y}), point({_settings.bed.x, y}), IM_COL32(56, 65, 75, 255));
   }
   for (std::size_t i = 0; i < _parts.size(); ++i)
   {
      const auto& p = _parts[i];
      if (p.plate != _plate)
      {
         continue;
      }
      const auto a = point(p.offset + glm::vec2(0, p.size.y)), b = point(p.offset + glm::vec2(p.size.x, 0));
      draw->AddRectFilled(a, b, IM_COL32(44, 119, 153, 255));
      draw->AddRect(a, b, IM_COL32(129, 208, 235, 255));
      const auto number = std::to_string(i + 1);
      draw->AddText(a, IM_COL32_WHITE, number.c_str());
   }
   ImGui::Dummy({side, side});
   ImGui::SameLine();
   ImGui::BeginChild("Parts", {0, side});
   for (std::size_t i = 0; i < _parts.size(); ++i)
   {
      const auto& p = _parts[i];
      if (p.plate >= 0 && p.plate != _plate)
      {
         continue;
      }
      ImGui::TextWrapped("%zu. %s", i + 1, p.name.c_str());
      if (!p.error.empty())
      {
         ImGui::TextWrapped("Cannot export - %s", p.error.c_str());
      }
      else
      {
         ImGui::Text("%.1f x %.1f x %.1f mm", p.size.x, p.size.y, p.size.z);
      }
      for (const auto& warning : p.warnings)
      {
         ImGui::TextWrapped("%s", warning.c_str());
      }
      ImGui::Separator();
   }
   ImGui::EndChild();
}

void PrintDialog::draw(EditorContext& context, VolumeSampler& sampler)
{
   if (!_open && !busy())
   {
      return;
   }
   const bool stale = context.document.revision() != _revision;
   if (busy())
   {
      if (stale || !_open)
      {
         _cancel = true;
      }
      step(context, sampler);
   }
   if (!_open)
   {
      return;
   }
   ImGui::SetNextWindowSize({850, 790}, ImGuiCond_FirstUseEver);
   if (ImGui::Begin("Prepare print plates", &_open, ImGuiWindowFlags_NoDocking))
   {
      ImGui::BeginDisabled(busy());
      const char* presets[] = {"180 mm", "220 mm", "256 mm", "300 mm"};
      constexpr float widths[] = {180, 220, 256, 300};
      bool changed = false;
      for (int i = 0; i < 4; ++i)
      {
         if (i)
         {
            ImGui::SameLine();
         }
         if (ImGui::Button(presets[i]))
         {
            _settings.bed = glm::vec2(widths[i]);
            changed = true;
         }
      }
      ImGui::SameLine();
      changed |= ImGui::Checkbox("Split by base material", &_settings.split);
      changed |= ImGui::DragFloat2("Plate (mm)", &_settings.bed.x, 1, 10, 2000, "%.1f", ImGuiSliderFlags_AlwaysClamp);
      changed |= ImGui::DragFloat("Minimum wall (mm)", &_settings.wall, 0.05f, 0.05f, 10, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      changed |= ImGui::DragFloat("Nozzle (mm)", &_settings.nozzle, 0.05f, 0.05f, 3, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      changed |= ImGui::DragFloat("Sampling step (mm)", &_settings.resolution, 0.05f, 0.05f, 5, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      if (changed)
      {
         _parts.clear();
         _status.clear();
         _plates = 0;
      }
      if (ImGui::Button("Prepare all parts"))
      {
         begin(context);
      }
      ImGui::EndDisabled();
      if (busy())
      {
         ImGui::SameLine();
         if (ImGui::Button("Cancel"))
         {
            _cancel = true;
         }
         ImGui::Text("Preparing %zu of %zu", _next, _sources.size());
      }
      else if (stale)
      {
         ImGui::TextWrapped("Scene changed. Prepare again before exporting.");
      }
      else if (!_parts.empty())
      {
         ImGui::TextWrapped("Top view of part envelopes. Thickness checks are estimates. Verify supports and layer paths in your slicer.");
         if (_settings.resolution > std::min(_settings.wall, _settings.nozzle) * 0.5f)
         {
            ImGui::TextWrapped("Sampling may miss fine details. Use a smaller step for thin features.");
         }
         preview();
         ImGui::InputText("New folder", &_folder);
         const bool blocked = std::any_of(_parts.begin(), _parts.end(), [](const auto& p) { return p.plate < 0; });
         ImGui::BeginDisabled(blocked || _folder.empty());
         if (ImGui::Button("Export one STL per part"))
         {
            const auto directory = std::filesystem::path(std::u8string(_folder.begin(), _folder.end()));
            if (printing::exportParts(directory, _parts, _status))
            {
               _status = "Exported " + std::to_string(_parts.size()) + " STL files.";
            }
         }
         ImGui::EndDisabled();
      }
      if (!_status.empty())
      {
         ImGui::TextWrapped("%s", _status.c_str());
      }
   }
   ImGui::End();
   if (!_open && !busy())
   {
      _parts.clear();
   }
}
