#include "editor/surfacefixtool.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <memory>
#include <optional>
#include <string>

#include "core/shadergenerator.h"
#include "core/surfacemap.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/surfacemapediting.h"
#include "editor/theme.h"
#include "gpu/surfacesampler.h"

namespace
{
constexpr auto tool_id = "surface_fix";
constexpr float drag_pixels = 6.0f;       // a press that moves less than this is a click
constexpr float seam_grab_share = 0.04f;  // a press this close to the seam (share of the row) grabs it
constexpr float sample_step_mm = 1.0f;    // the sampler's occlusion and curvature reach; neither is read here
constexpr float full_turn_degrees = 360.0f;
constexpr float stroke_thickness = 2.0f;
constexpr float arrow_head_pixels = 10.0f;

/// \brief the surface coordinates under a point, as the surface checker's looks give them (surfaceCheckStatements).
struct PartPoint
{
   int part = -1;
   float along = 0.0f;
   float part_length = 0.0f;
   float around = 0.0f;
   float ring = 0.0f;
};

enum class Gesture
{
   None,
   SetStartOrDirection,
   TurnSeam,
};

// the shortest way from one share of a turn to another, -0.5..0.5
float aroundStep(float from, float to)
{
   const float step = to - from;
   return step - std::round(step);
}

class SurfaceFixTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      context.hint =
         "Fix surface: click a part to start its rows there, drag across it to set their direction, drag its "
         "seam line to turn the seam";
      if (input.left_clicked && input.hovered)
      {
         press(context, input);
      }
      if ((_gesture != Gesture::None) && input.left_down)
      {
         drag(context, input);
      }
      if ((_gesture != Gesture::None) && input.left_released)
      {
         release(context, input);
      }
      context.tool_busy = (_gesture != Gesture::None);
      return true;
   }

   void drawOverlay(EditorContext&, const ViewportInput& input, ImDrawList& draw) const
   {
      if ((_gesture != Gesture::SetStartOrDirection) || !_dragged)
      {
         return;
      }
      const glm::vec2 from = input.screen_origin + _press_mouse;
      const glm::vec2 to = input.screen_origin + input.mouse;
      const ImU32 color = theme::color(theme::colors().accent);
      draw.AddLine(ImVec2(from.x, from.y), ImVec2(to.x, to.y), color, stroke_thickness);
      const glm::vec2 back = glm::normalize(from - to) * arrow_head_pixels;
      const glm::vec2 side(-back.y * 0.5f, back.x * 0.5f);
      draw.AddTriangleFilled(
         ImVec2(to.x, to.y),
         ImVec2(to.x + back.x + side.x, to.y + back.y + side.y),
         ImVec2(to.x + back.x - side.x, to.y + back.y - side.y),
         color
      );
   }

   void drawOptions(EditorContext& context)
   {
      ImGui::TextWrapped(
         "Click a part: its rows start at the end nearest the click. Drag across a part: the rows go the way you drag, "
         "along it or round it. Drag a seam line: the seam follows. The checker shows the result."
      );
      SceneObject* object = context.document.scene().find(context.document.primary());
      NodeInstance* map = (object != nullptr) ? surfaceMapOf(context, *object) : nullptr;
      if ((map == nullptr) || map->part_fixes.empty())
      {
         ImGui::TextDisabled("The selected shape has no fixes.");
         return;
      }
      for (auto& fix : map->part_fixes)
      {
         ImGui::PushID(fix.part);
         ImGui::SeparatorText(("Part " + std::to_string(fix.part)).c_str());
         bool changed = ImGui::Checkbox("Rows start at the other end", &fix.from_other_end);
         changed |= ImGui::Checkbox("Rows go round the other way", &fix.reversed);
         changed |= ImGui::SliderFloat("Seam turn", &fix.seam_turn_degrees, -180.0f, 180.0f, "%.0f deg");
         if (changed)
         {
            context.document.touch();
         }
         ImGui::PopID();
      }
      if (ImGui::Button(ICON_FA_ROTATE_LEFT "  Clear fixes"))
      {
         map->part_fixes.clear();
         context.document.touch();
      }
   }

private:
   void press(EditorContext& context, const ViewportInput& input)
   {
      _gesture = Gesture::None;
      _dragged = false;
      _object = input.object_at(input.mouse);
      const auto point = sample(context, input, input.mouse);
      if (!point)
      {
         return;
      }
      SceneObject* object = context.document.scene().find(_object);
      if ((object == nullptr) || (object->kind != SceneObject::Kind::Shape))
      {
         return;
      }
      if (surfaceMapOf(context, *object) == nullptr)
      {
         addSurfaceMap(context, *object);
      }
      // the checker is how the fixes are seen
      context.settings.surface_check_display = true;
      _press = *point;
      _press_mouse = input.mouse;
      const float to_seam = std::min(point->around, 1.0f - point->around);
      _gesture = (to_seam < seam_grab_share) ? Gesture::TurnSeam : Gesture::SetStartOrDirection;
   }

   void drag(EditorContext& context, const ViewportInput& input)
   {
      _dragged = _dragged || (glm::length(input.mouse - _press_mouse) >= drag_pixels);
      if (!_dragged || (_gesture != Gesture::TurnSeam))
      {
         return;
      }
      const auto point = sample(context, input, input.mouse);
      SurfacePartFix* fix = pressedFix(context);
      if (!point || (point->part != _press.part) || (fix == nullptr))
      {
         return;
      }
      // the seam is where the fixed coordinates go round to 0: turn it onto the mouse
      fix->seam_turn_degrees = std::remainder(fix->seam_turn_degrees - point->around * full_turn_degrees, full_turn_degrees);
      context.document.touch();
   }

   void release(EditorContext& context, const ViewportInput& input)
   {
      const Gesture gesture = _gesture;
      _gesture = Gesture::None;
      if (gesture != Gesture::SetStartOrDirection)
      {
         return;
      }
      // the part's fix is only made when the gesture changes it, so a click that leaves the rows as they are adds no
      // empty entry to the Surface Map
      const auto flip = [&](bool SurfacePartFix::*setting)
      {
         if (SurfacePartFix* fix = pressedFix(context))
         {
            fix->*setting = !(fix->*setting);
            context.document.touch();
         }
      };
      if (!_dragged)
      {
         // a click: the rows start at the end nearest it
         if (_press.along > 0.5f * _press.part_length)
         {
            flip(&SurfacePartFix::from_other_end);
         }
         return;
      }
      const auto point = sample(context, input, input.mouse);
      if (!point || (point->part != _press.part))
      {
         return;
      }
      const float along_mm = point->along - _press.along;
      const float around_mm = aroundStep(_press.around, point->around) * _press.ring;
      if (std::abs(along_mm) >= std::abs(around_mm))
      {
         // along the part: the rows follow the drag from its start to its end
         if (along_mm < 0.0f)
         {
            flip(&SurfacePartFix::from_other_end);
         }
         return;
      }
      if (around_mm < 0.0f)
      {
         flip(&SurfacePartFix::reversed);
      }
   }

   // the coordinates under a pixel on the pressed object, as they are now (fixes included)
   std::optional<PartPoint> sample(EditorContext& context, const ViewportInput& input, const glm::vec2& mouse)
   {
      const auto position = input.surface_at(mouse);
      if (!position || (input.object_at(mouse) != _object))
      {
         return std::nullopt;
      }
      const GeneratedScene code = generateSurfaceCheckCode(context.document.scene(), context.library);
      std::vector<SurfaceSample> samples;
      std::string error;
      if (!code.errors.empty() ||
          !_sampler.sample(code, {*position}, {-input.ray_direction}, sample_step_mm, sample_step_mm, samples, error))
      {
         return std::nullopt;
      }
      const SurfaceSample& found = samples.front();
      // the checker look: colour (around, along, part + 1), roughness the ring, metallic the part's length
      if (found.color.z < 0.5f)
      {
         return std::nullopt;  // the shape gives no coordinates
      }
      return PartPoint{static_cast<int>(std::lround(found.color.z - 1.0f)), found.color.y, found.metallic, found.color.x, found.roughness};
   }

   NodeInstance* surfaceMapOf(EditorContext& context, SceneObject& object) const
   {
      for (auto& modifier : object.modifiers)
      {
         const NodeType* type = context.library.find(modifier.type_id);
         if ((type != nullptr) && surfacemap::isSurfaceMap(*type))
         {
            return &modifier;
         }
      }
      return nullptr;
   }

   void addSurfaceMap(EditorContext& context, SceneObject& object) const
   {
      const NodeType* type = context.library.find(surfacemap::node_id);
      if (type == nullptr)
      {
         return;
      }
      object.modifiers.push_back(NodeInstance::fromType(*type));
      surfacemapediting::fitToObject(context, object, object.modifiers.back());
      context.document.touch();
   }

   SurfacePartFix* pressedFix(EditorContext& context) const
   {
      SceneObject* object = context.document.scene().find(_object);
      NodeInstance* map = (object != nullptr) ? surfaceMapOf(context, *object) : nullptr;
      if ((map == nullptr) || (_press.part < 0))
      {
         return nullptr;
      }
      return &surfacemap::partFix(*map, _press.part);
   }

   SurfaceSampler _sampler;
   Gesture _gesture = Gesture::None;
   bool _dragged = false;
   int _object = -1;
   PartPoint _press;
   glm::vec2 _press_mouse{0.0f};
};
}  // namespace

namespace surfacefixtool
{
void addSurfaceFixTool(EditorExtensions& extensions)
{
   auto tool = std::make_shared<SurfaceFixTool>();
   ViewportToolExtension extension;
   extension.id = tool_id;
   extension.name = "Fix surface";
   extension.icon = ICON_FA_CHESS_BOARD;
   extension.tooltip =
      "Fix how patterns lie on a part, right on the model, no UV editor: click to start its rows there, drag across it to "
      "set their direction, drag its seam line to move the seam out of sight";
   extension.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   extension.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   extension.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(extension));
}
}  // namespace surfacefixtool
