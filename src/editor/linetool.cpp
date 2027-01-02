#include "editor/linetool.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cmath>
#include <glm/geometric.hpp>
#include <memory>
#include <optional>
#include <string>

#include "core/linepart.h"
#include "core/partobject.h"
#include "core/units.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/modelingtools.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/valuecard.h"

namespace
{
constexpr float click_pixels = 4.0f;  // a release closer than this to the press is a click
constexpr float marker_radius = 4.0f;
constexpr float line_thickness = 2.0f;
constexpr float label_offset = 16.0f;  // from the cursor, so the label does not hide the end
constexpr float hint_top = 44.0f;      // below the view's own buttons
constexpr float label_background_alpha = 0.75f;
constexpr float flat_enough = 0.7f;  // a surface whose normal points up at least this much carries the part
constexpr float grazing = 0.15f;     // a view this close to level meets the floor too far away to draw on it
constexpr float parallel_epsilon = 1e-4f;

/// \brief where the ray meets a plane in front of the eye.
std::optional<glm::vec3> hitPlane(const ViewportInput& input, const glm::vec3& point, const glm::vec3& normal)
{
   const float towards = glm::dot(input.ray_direction, normal);
   const float t = (std::abs(towards) > parallel_epsilon) ? (glm::dot(point - input.ray_origin, normal) / towards) : -1.0f;
   return (t > 0.0f) ? std::optional(input.ray_origin + t * input.ray_direction) : std::nullopt;
}

bool hasRay(const ViewportInput& input)
{
   // a mouse outside the window has none
   return std::isfinite(glm::dot(input.ray_origin, input.ray_origin)) && std::isfinite(glm::dot(input.ray_direction, input.ray_direction));
}

void drawLabel(ImDrawList& draw, ImVec2 at, const std::string& text)
{
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const ImVec2 padding = ImGui::GetStyle().FramePadding;
   draw.AddRectFilled(
      {at.x - padding.x, at.y - padding.y},
      {at.x + size.x + padding.x, at.y + size.y + padding.y},
      theme::color(theme::colors().app_background, label_background_alpha),
      ImGui::GetStyle().FrameRounding
   );
   draw.AddText(at, theme::color(theme::colors().text), text.c_str());
}

class LineTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      const NodeType* part = context.library.find(context.create_type_id);
      if ((part == nullptr) || !linepart::isLine(*part))
      {
         return false;
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
      {
         const bool drawing = _start.has_value();
         _start.reset();
         return drawing;
      }
      if (_start && !input.left_down && !input.left_released)
      {
         _start.reset();  // the tool was switched off while drawing
      }
      if ((input.hovered || _start) && hasRay(input))
      {
         _cursor = pointUnder(context, input, *part);
      }
      else if (!_start)
      {
         _cursor.reset();
      }
      if (input.left_clicked && _cursor)
      {
         _start = _cursor;
         _pressed_at = input.mouse;
      }
      if (!_start || !input.left_released)
      {
         return true;
      }
      const bool dragged = glm::distance(input.mouse, _pressed_at) > theme::px(click_pixels);
      create(context, *part, *_start, (dragged && _cursor) ? _cursor : std::nullopt);
      _start.reset();
      return false;
   }

   void drawOverlay(const EditorContext& context, const ViewportInput& input, ImDrawList& draw) const
   {
      const NodeType* part = context.library.find(context.create_type_id);
      if (part == nullptr)
      {
         return;
      }
      if (!_start)
      {
         const std::string hint = part->name + ": press where it starts and drag to where it ends. A click places a standard one.";
         const float width = ImGui::CalcTextSize(hint.c_str()).x;
         drawLabel(
            draw, {input.screen_origin.x + 0.5f * (input.viewport_size.x - width), input.screen_origin.y + theme::px(hint_top)}, hint
         );
      }
      const ImU32 color = theme::color(theme::colors().accent);
      const auto mark = [&](const glm::vec3& point)
      {
         if (const auto at = input.toScreen(point))
         {
            draw.AddCircleFilled({at->x, at->y}, theme::px(marker_radius), color);
         }
      };
      if (_cursor)
      {
         mark(*_cursor);
      }
      if (!_start || !_cursor)
      {
         return;
      }
      mark(*_start);
      const auto from = input.toScreen(*_start);
      const auto to = input.toScreen(*_cursor);
      if (from && to)
      {
         draw.AddLine({from->x, from->y}, {to->x, to->y}, color, theme::px(line_thickness));
      }
      NodeInstance shape = NodeInstance::fromType(*part);
      if (const auto placed = linepart::drawBetween(shape, *part, *_start, *_cursor))
      {
         std::string text = formatLength(glm::distance(*_start, placed->end), context.settings.display_unit);
         if (const int links = part->parameterIndex("links"); links >= 0)
         {
            const int count = static_cast<int>(shape.values[static_cast<std::size_t>(links)].x);
            text = std::to_string(count) + ((count == 1) ? " link, " : " links, ") + text;
         }
         const glm::vec2 at = input.screen_origin + input.mouse + theme::px(label_offset);
         drawLabel(draw, {at.x, at.y}, text);
      }
   }

   static void drawOptions(const EditorContext& context)
   {
      const NodeType* part = context.library.find(context.create_type_id);
      ImGui::Text("Drawing: %s", (part != nullptr) ? part->name.c_str() : "");
      ImGui::BulletText("Press where it starts, drag to where it ends");
      ImGui::BulletText("A click places one of the usual length");
      ImGui::TextWrapped("On a model it starts and ends on the surface, beside it on the floor.");
      ImGui::TextDisabled("Esc or right-click stops.");
   }

private:
   /// \brief the point for an end of the part: on the surface under the cursor, else on the floor, or beside the
   /// start when the view does not show the floor there.
   /// On ground that faces up it is raised, so that the part lies on it instead of in it.
   std::optional<glm::vec3> pointUnder(const EditorContext& context, const ViewportInput& input, const NodeType& part) const
   {
      const glm::vec3 up{0.0f, 0.0f, 1.0f};
      const glm::vec3 lift = linepart::halfThickness(NodeInstance::fromType(part), part) * up;
      if (const auto hit = modelingtools::surfaceHit(input))
      {
         return hit->position + ((hit->normal.z > flat_enough) ? lift : glm::vec3(0.0f));
      }
      if (const auto edge = input.surface_at ? input.surface_at(input.mouse) : std::nullopt)
      {
         return edge;
      }
      auto point = (std::abs(input.ray_direction.z) < grazing) ? std::nullopt : hitPlane(input, lift, up);
      if (!point)
      {
         return hitPlane(input, _start.value_or(context.focus_point()), input.ray_direction);
      }
      const float grid = context.settings.snap_enabled ? context.settings.grid_snap_mm : 0.0f;
      if (grid > 0.0f)
      {
         point->x = std::round(point->x / grid) * grid;
         point->y = std::round(point->y / grid) * grid;
      }
      return point;
   }

   /// \param to the other end; without one the part keeps its usual length, with its middle at `from`
   static void create(EditorContext& context, const NodeType& part, const glm::vec3& from, const std::optional<glm::vec3>& to)
   {
      const int id = modelingtools::createObject(context, part, BooleanMode::Union, from);
      SceneObject* object = context.document.scene().find(id);
      if (object == nullptr)
      {
         return;
      }
      if (const auto placed = to ? linepart::drawBetween(object->shape, part, from, *to) : std::nullopt)
      {
         scenecommands::setWorldMatrix(context.document.scene(), id, placed->matrix);
         context.document.touch();
      }
      valuecard::openForSelection(context);
   }

   std::optional<glm::vec3> _start;   //!< while the button is held
   std::optional<glm::vec3> _cursor;  //!< the point under the mouse
   glm::vec2 _pressed_at{0.0f};
};
}  // namespace

void linetool::start(EditorContext& context, const NodeType& part)
{
   context.value_card.reset();
   context.create_type_id = part.id;
   context.active_tool = tool_id;
}

void linetool::addLineTool(EditorExtensions& extensions)
{
   auto line = std::make_shared<LineTool>();
   ViewportToolExtension tool;
   tool.id = tool_id;
   tool.name = "Draw from start to end";
   tool.icon = ICON_FA_PEN_RULER;
   tool.tooltip = "Press where it starts and drag to where it ends";
   tool.started_by_panel = true;
   tool.update = [line](EditorContext& context, const ViewportInput& input) { return line->update(context, input); };
   tool.draw_overlay = [line](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { line->drawOverlay(context, input, draw); };
   tool.draw_options = [](EditorContext& context) { LineTool::drawOptions(context); };
   extensions.addViewportTool(std::move(tool));
}
