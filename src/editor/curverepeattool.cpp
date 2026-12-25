#include "editor/curverepeattool.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <memory>
#include <string>
#include <vector>

#include "core/curverepeat.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/modelingtools.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float stroke_thickness = 2.0f;
constexpr float preview_radius = 4.0f;
constexpr float sample_share = 0.1f;       // a new stroke point once the mouse moved this share of the spacing on the model
constexpr float fallback_size_mm = 10.0f;  // the part's size when its box is not measured yet

class CurveRepeatTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right));
      if (cancel)
      {
         if (_stroke.empty())
         {
            return false;
         }
         clearStroke();
         return true;
      }
      const SceneObject* part = sourcePart(context);
      if (part == nullptr)
      {
         context.hint = "Repeat along curve: select the part to repeat first";
         return true;
      }
      _source = part->id;
      _part_size = partSize(context, part->id);
      context.hint = "Repeat along curve: drag over the model to line up copies of " + part->name;
      if (input.left_clicked && input.hovered)
      {
         clearStroke();
         _drawing = true;
      }
      if (_drawing && input.left_down)
      {
         addPoint(input);
      }
      context.tool_busy = _drawing;
      if (_drawing && input.left_released)
      {
         _drawing = false;
         create(context);
         clearStroke();
      }
      return true;
   }

   void drawOverlay(EditorContext&, const ViewportInput& input, ImDrawList& draw) const
   {
      std::vector<ImVec2> screen;
      for (const glm::vec3& point : _stroke)
      {
         if (const auto at = input.toScreen(point))
         {
            screen.emplace_back(at->x, at->y);
         }
      }
      const ImU32 color = theme::color(theme::colors().accent);
      if (screen.size() >= 2)
      {
         draw.AddPolyline(screen.data(), static_cast<int>(screen.size()), color, ImDrawFlags_None, theme::px(stroke_thickness));
      }
      // where the copies will stand
      for (const curverepeat::Placement& placement : curverepeat::placements(_stroke, _normals, settings()))
      {
         if (const auto at = input.toScreen(placement.position))
         {
            draw.AddCircle({at->x, at->y}, theme::px(preview_radius), color, 0, theme::px(stroke_thickness));
         }
      }
   }

   void drawOptions(EditorContext&)
   {
      ImGui::TextWrapped(
         "Select a part, then drag over the model: copies of the part line up along the stroke, standing on the surface. "
         "They go into a new group and stay editable one by one. Esc stops."
      );
      numberRow("Spacing", &_spacing_share, 0.1f, 10.0f, "Copies this many part sizes apart: 1 lets them touch, more leaves gaps");
      numberRow("Size", &_settings.scale, 0.05f, 10.0f, "The size of the copies, as a share of the part");
      numberRow("End size", &_settings.end_scale, 0.05f, 4.0f, "The size of the last copy as a share of the first: below 1 they shrink");
      numberRow(
         "Lift", &_lift_share, -1.0f, 1.0f, "How far the copies stand off the surface, as a share of their size; below 0 sinks them in"
      );
      float smoothing = static_cast<float>(_settings.smoothing);
      if (numberRow("Smoothing", &smoothing, 0.0f, 10.0f, "How much the wobble of the hand is evened out"))
      {
         _settings.smoothing = static_cast<int>(smoothing + 0.5f);
      }
      ImGui::Checkbox("Follow the curve", &_settings.follow_curve);
      widgets::tooltip("Turn each copy along the stroke and stand it on the surface; off keeps the part's own rotation");
      widgets::rowLabel("Mode");
      for (const BooleanMode mode : {BooleanMode::Union, BooleanMode::Subtract})
      {
         if (mode != BooleanMode::Union)
         {
            ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
         }
         const bool active = (_mode == mode);
         ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
         if (ImGui::Button(widgets::modeName(mode)))
         {
            _mode = mode;
         }
         ImGui::PopStyleColor();
      }
      widgets::tooltip("Add puts the copies on the model; Subtract carves them out, for a row of holes or studs pressed in");
   }

private:
   static bool numberRow(const char* label, float* value, float min_value, float max_value, const char* tip)
   {
      widgets::rowLabel(label);
      widgets::NumberSpec spec;
      spec.format = "%.2f";
      spec.min_value = min_value;
      spec.max_value = max_value;
      spec.step = 0.05f;
      ImGui::PushID(label);
      const bool changed = widgets::numberValue("##value", value, 1, spec);
      ImGui::PopID();
      widgets::tooltip(tip);
      return changed;
   }

   /// the selected object, unless it is a light or the scene itself
   static const SceneObject* sourcePart(const EditorContext& context)
   {
      const SceneObject* part = context.document.scene().find(context.document.primary());
      return ((part == nullptr) || (part->id == 0) || (part->kind == SceneObject::Kind::Light)) ? nullptr : part;
   }

   static float partSize(const EditorContext& context, int id)
   {
      const auto bounds = context.scene_bounds ? context.scene_bounds->boundsOf(id) : std::nullopt;
      if (!bounds)
      {
         return fallback_size_mm;
      }
      const glm::vec3 size = bounds->max - bounds->min;
      return std::max({size.x, size.y, size.z, 0.01f});
   }

   curverepeat::Settings settings() const
   {
      curverepeat::Settings result = _settings;
      result.spacing = _spacing_share * _part_size;
      result.lift = _lift_share * _part_size * _settings.scale;
      return result;
   }

   void addPoint(const ViewportInput& input)
   {
      const auto hit = modelingtools::surfaceHit(input);
      if (!hit)
      {
         return;
      }
      if (_stroke.empty() || (glm::distance(_stroke.back(), hit->position) >= sample_share * settings().spacing))
      {
         _stroke.push_back(hit->position);
         _normals.push_back(hit->normal);
      }
   }

   void clearStroke()
   {
      _stroke.clear();
      _normals.clear();
      _drawing = false;
   }

   void create(EditorContext& context)
   {
      const NodeType* operation = context.library.findOperation(_mode, "sharp");
      const auto places = curverepeat::placements(_stroke, _normals, settings());
      if ((operation == nullptr) || places.empty())
      {
         return;
      }
      Document& document = context.document;
      const int group = curverepeat::repeat(document.scene(), _source, places, *operation);
      if (group == 0)
      {
         return;
      }
      // the part stays selected, so the next stroke repeats it again
      document.touch();
      context.log.add(
         LogWindow::Level::Info,
         "Repeat along curve: " + std::to_string(places.size()) + " copies in the new group \"" + document.scene().find(group)->name + "\""
      );
   }

   curverepeat::Settings _settings;
   float _spacing_share = 1.2f;
   float _lift_share = 0.0f;
   float _part_size = fallback_size_mm;
   int _source = -1;
   BooleanMode _mode = BooleanMode::Union;
   std::vector<glm::vec3> _stroke;   // world points
   std::vector<glm::vec3> _normals;  // the surface normal at each stroke point
   bool _drawing = false;
};
}  // namespace

namespace curverepeattool
{
void addCurveRepeatTool(EditorExtensions& extensions)
{
   auto tool = std::make_shared<CurveRepeatTool>();
   ViewportToolExtension extension;
   extension.id = tool_id;
   extension.name = "Repeat along curve";
   extension.icon = ICON_FA_ELLIPSIS;
   extension.tooltip =
      "Draw a stroke on the model and copies of the selected part line up along it, like ZBrush's Insert Multi Mesh curve: "
      "rivets, studs, scales, chain links";
   extension.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   extension.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   extension.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(extension));
}
}  // namespace curverepeattool
