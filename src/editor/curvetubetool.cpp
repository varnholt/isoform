#include "editor/curvetubetool.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <memory>
#include <vector>

#include "core/curvetube.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float stroke_thickness = 2.0f;
constexpr float sample_share = 0.25f;  // a new stroke point once the mouse moved this share of the radius on the model
constexpr float max_radius_mm = 1000.0f;

class CurveTubeTool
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
         _stroke.clear();
         _drawing = false;
         return true;
      }
      context.hint = "Curve tube: drag over the model to draw the tube's path";
      if (input.left_clicked && input.hovered)
      {
         _stroke.clear();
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
         _stroke.clear();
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
      if (screen.size() >= 2)
      {
         draw.AddPolyline(
            screen.data(),
            static_cast<int>(screen.size()),
            theme::color(theme::colors().accent),
            ImDrawFlags_None,
            theme::px(stroke_thickness)
         );
      }
   }

   void drawOptions(EditorContext& context)
   {
      ImGui::TextWrapped(
         "Drag over the model: a tube follows the stroke as a new Skeleton shape, so Edit balls can reshape and pose it later. "
         "Esc stops."
      );
      widgets::lengthField("Radius", &_settings.radius, 1, context.settings.display_unit, skeleton::min_radius, max_radius_mm);
      widgets::tooltip("The tube's radius where the stroke starts");
      numberRow(
         "End size",
         &_settings.end_scale,
         0.0f,
         4.0f,
         "The radius at the end as a share of the start: below 1 tapers to a point, like a horn"
      );
      numberRow("Lift", &_lift, 0.0f, 1.0f, "0: the tube's middle runs along the surface, half buried; 1: it lies on top of the surface");
      numberRow("Spacing", &_settings.spacing, 0.25f, 4.0f, "Balls this many radii apart: smaller follows the stroke more closely");
      float smoothing = static_cast<float>(_settings.smoothing);
      if (numberRow("Smoothing", &smoothing, 0.0f, 10.0f, "How much the wobble of the hand is evened out"))
      {
         _settings.smoothing = static_cast<int>(smoothing + 0.5f);
      }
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
      widgets::tooltip("Add puts the tube on the model; Subtract carves a groove along the stroke");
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

   void addPoint(const ViewportInput& input)
   {
      if (!input.surface_at)
      {
         return;
      }
      const auto hit = input.surface_at(input.mouse);
      if (!hit)
      {
         return;
      }
      // lifted towards the viewer, which is off the surface for the part of the model in view
      const glm::vec3 point = *hit - glm::normalize(input.ray_direction) * (_lift * _settings.radius);
      if (_stroke.empty() || (glm::distance(_stroke.back(), point) >= sample_share * _settings.radius))
      {
         _stroke.push_back(point);
      }
   }

   void create(EditorContext& context)
   {
      const NodeType* type = context.library.find("skeleton");
      std::vector<SkeletonBall> balls = curvetube::balls(_stroke, _settings);
      if ((type == nullptr) || (balls.size() < 2))
      {
         return;
      }
      Document& document = context.document;
      const int id = scenecommands::createShape(document, context.library, *type, _mode, balls.front().position);
      SceneObject* object = document.scene().find(id);
      if (object == nullptr)
      {
         return;
      }
      const glm::mat4 to_object = glm::inverse(document.scene().worldMatrix(id));
      const float scale = glm::length(glm::vec3(to_object[0]));
      for (auto& ball : balls)
      {
         ball.position = glm::vec3(to_object * glm::vec4(ball.position, 1.0f));
         ball.radius *= scale;
      }
      object->shape.balls = std::move(balls);
      // a chain of round cones is already smooth where they meet; blending would only swell the joints
      const int blend = type->parameterIndex("blend");
      if ((blend >= 0) && (blend < static_cast<int>(object->shape.values.size())))
      {
         object->shape.values[static_cast<std::size_t>(blend)].x = 0.0f;
      }
      object->name = "Curve tube " + std::to_string(id);
      document.touch();
   }

   curvetube::Settings _settings;
   float _lift = 0.5f;
   BooleanMode _mode = BooleanMode::Union;
   std::vector<glm::vec3> _stroke;  // world points
   bool _drawing = false;
};
}  // namespace

namespace curvetubetool
{
void addCurveTubeTool(EditorExtensions& extensions)
{
   auto tool = std::make_shared<CurveTubeTool>();
   ViewportToolExtension extension;
   extension.id = tool_id;
   extension.name = "Curve tube";
   extension.icon = ICON_FA_BEZIER_CURVE;
   extension.tooltip = "Draw a stroke on the model and a tube follows it, like ZBrush's CurveTube: for cables, veins, horns, handles";
   extension.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   extension.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   extension.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(extension));
}
}  // namespace curvetubetool
