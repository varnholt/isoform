#include "editor/printdialog.h"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <glm/common.hpp>
#include <map>
#include "core/samplingregion.h"
#include "editor/commands.h"
#include "editor/editorcontext.h"
#include "editor/editoricons.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "gpu/volumesampler.h"

namespace
{
using printing::Part;
using Parts = std::vector<Part>;
using Materials = std::map<int, int>;
// a part's grid stays below this many samples, so building all parts at once fits in memory
constexpr double max_part_samples = 16.0e6;
constexpr float dialog_width = 850.0f;
constexpr float dialog_height = 790.0f;
constexpr float plate_presets_mm[] = {180.0f, 220.0f, 256.0f, 300.0f};  // common printer beds
constexpr float min_plate_mm = 10.0f;
constexpr float max_plate_mm = 2000.0f;
constexpr float min_wall_mm = 0.05f;
constexpr float max_wall_mm = 10.0f;
constexpr float min_nozzle_mm = 0.05f;
constexpr float max_nozzle_mm = 3.0f;
constexpr float min_sampling_mm = 0.05f;
constexpr float max_sampling_mm = 5.0f;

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
   if (!code.errors.empty())
   {
      error = code.errors.front();
      return false;
   }
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(scene), error);
   if (!bounds)
   {
      if (error.empty())
      {
         error = "Empty or unbounded part. Check the cuts.";
      }
      return false;
   }
   DistanceGrid grid = gridAround(*bounds, settings.resolution);
   if (sampleCount(grid) > max_part_samples)
   {
      error = "Grid too large. Increase the sampling step.";
      return false;
   }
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
      if (!sampler.sampleObjectIds(code, grid, error))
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
   const theme::Colors& colors = theme::colors();
   draw->AddRectFilled(pos, point({_settings.bed.x, 0}), theme::color(colors.app_background));
   for (float x = 10; x < _settings.bed.x; x += 10)
   {
      draw->AddLine(point({x, 0}), point({x, _settings.bed.y}), theme::color(colors.border));
   }
   for (float y = 10; y < _settings.bed.y; y += 10)
   {
      draw->AddLine(point({0, y}), point({_settings.bed.x, y}), theme::color(colors.border));
   }
   for (std::size_t i = 0; i < _parts.size(); ++i)
   {
      const auto& p = _parts[i];
      if (p.plate != _plate)
      {
         continue;
      }
      const auto a = point(p.offset + glm::vec2(0, p.size.y)), b = point(p.offset + glm::vec2(p.size.x, 0));
      draw->AddRectFilled(a, b, theme::color(colors.accent_soft));
      draw->AddRect(a, b, theme::color(colors.accent));
      const auto number = std::to_string(i + 1);
      draw->AddText(a, theme::color(colors.text), number.c_str());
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
   widgets::placeDialog(dialog_width, dialog_height);
   const std::string title = editoricons::label(commandInfo(Command::PrintLayout).icon, "Prepare print plates") + "###print_plates";
   if (ImGui::Begin(title.c_str(), &_open, ImGuiWindowFlags_NoDocking))
   {
      const DisplayUnit unit = context.settings.display_unit;
      ImGui::BeginDisabled(busy());
      bool changed = false;
      widgets::sectionHeading("Printer");
      changed |= widgets::lengthField("Plate size", &_settings.bed.x, 2, unit, min_plate_mm, max_plate_mm);
      widgets::rowLabel("Square plates");
      for (std::size_t i = 0; i < std::size(plate_presets_mm); ++i)
      {
         if (i > 0)
         {
            ImGui::SameLine();
         }
         const std::string label = formatLength(plate_presets_mm[i], unit);
         if (ImGui::Button(label.c_str()))
         {
            _settings.bed = glm::vec2(plate_presets_mm[i]);
            changed = true;
         }
         widgets::tooltip("Sets the plate to this width and depth");
      }
      changed |= widgets::lengthField("Nozzle", &_settings.nozzle, 1, unit, min_nozzle_mm, max_nozzle_mm);
      changed |= widgets::lengthField("Minimum wall", &_settings.wall, 1, unit, min_wall_mm, max_wall_mm);
      widgets::sectionHeading("Parts");
      widgets::rowLabel("Split by material");
      changed |= ImGui::Checkbox("##split", &_settings.split);
      widgets::tooltip("One part per base material, so each colour of filament prints on its own");
      changed |= widgets::lengthField("Sampling step", &_settings.resolution, 1, unit, min_sampling_mm, max_sampling_mm);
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
         widgets::sectionHeading("Result");
         ImGui::TextWrapped("Top view of part envelopes. Thickness checks are estimates. Verify supports and layer paths in your slicer.");
         if (_settings.resolution > std::min(_settings.wall, _settings.nozzle) * 0.5f)
         {
            ImGui::TextWrapped("Sampling may miss fine details. Use a smaller step for thin features.");
         }
         preview();
         widgets::sectionHeading("Export");
         widgets::rowLabel("New folder");
         ImGui::InputText("##folder", &_folder);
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
