#include "editor/outlineediting.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/matrix.hpp>
#include <memory>
#include <optional>
#include <ranges>
#include <string>

#include "core/outlinecurve.h"
#include "core/outlinetangents.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/theme.h"

namespace
{
constexpr float handle_half_size = 4.0f;  // pixels; points are small squares, as spline vertices in 3ds Max
constexpr float handle_pick_radius = 9.0f;
constexpr float segment_pick_distance = 6.0f;
constexpr float line_thickness = 1.5f;
constexpr float hovered_line_thickness = 3.0f;
constexpr float insert_marker_radius = 4.0f;
constexpr float label_offset = 6.0f;
constexpr float parallel_epsilon = 1e-4f;
constexpr float control_line_alpha = 0.45f;
constexpr float curve_step_radians = 0.08f;  // the drawn outline bends at most this much between two of its bits
// below this the profile plane is seen almost edge-on: points cannot be dragged on it with any precision
constexpr float edge_on_cosine = 0.15f;

/// \brief what the mouse is over: a point, a segment (from point index to the next) or nothing.
struct Hover
{
   int point = -1;
   int segment = -1;
};

glm::vec2 closestOnSegment(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b)
{
   const glm::vec2 ab = b - a;
   const float length_squared = glm::dot(ab, ab);
   const float t = (length_squared > 0.0f) ? std::clamp(glm::dot(p - a, ab) / length_squared, 0.0f, 1.0f) : 0.0f;
   return a + ab * t;
}

/// \brief a straight bit of the drawn outline on its plane, and the edge (from point index to the next) it belongs to.
struct Segment
{
   glm::vec2 a;
   glm::vec2 b;
   int edge = -1;
};

/// \brief the outline as the surface follows it, in short straight bits.
std::vector<Segment> curveSegments(const std::vector<glm::vec3>& points)
{
   std::vector<Segment> segments;
   for (const outlinecurve::Piece& piece : outlinecurve::pieces(points))
   {
      const std::vector<glm::vec2> samples = outlinecurve::sample(piece, curve_step_radians);
      for (std::size_t i = 0; i + 1 < samples.size(); ++i)
      {
         segments.push_back({samples[i], samples[i + 1], piece.edge});
      }
   }
   return segments;
}

// Offset 2D changes the zero contour, not the stored points. Project the displayed
// handles onto that contour and keep editing the original coordinates via the grab offset.
std::vector<glm::vec3> displayPoints(const SceneObject& object)
{
   auto points = object.shape.points;
   float grow = 0;
   for (const auto& modifier : object.modifiers)
   {
      if (modifier.enabled && modifier.type_id == "offset_2d" && !modifier.values.empty())
      {
         grow += modifier.values.front().x;
      }
   }
   if (grow == 0)
   {
      return points;
   }
   const auto curve = outlinecurve::pieces(points);
   if (curve.empty())
   {
      return points;
   }
   const auto distance = [&](glm::vec2 p) { return outlinecurve::signedDistance(curve, p) - grow; };
   for (auto& point : points)
   {
      if (point.z == outlinecurve::handle)
      {
         continue;
      }
      glm::vec2 p(point);
      const glm::vec2 dx(0.001f, 0), dy(0, 0.001f);
      for (int step = 0; step < 6; ++step)
      {
         const float error = distance(p);
         if (std::abs(error) < 0.001f)
         {
            break;
         }
         const glm::vec2 normal(distance(p + dx) - distance(p - dx), distance(p + dy) - distance(p - dy));
         if (glm::length(normal) < 1e-6f)
         {
            break;
         }
         p -= error * glm::normalize(normal);
      }
      if (std::abs(distance(p)) < 0.01f)
      {
         point = glm::vec3(p, point.z);
      }
   }
   return points;
}

/// \brief Edit points: the outline's points as handles on its profile plane. Drag a point to move it, click the
/// outline between two points to add one there, Delete (or the button) removes the picked point.
class EditPointsTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      SceneObject* object = context.document.scene().find(context.document.primary());
      std::vector<glm::vec3>* points = outlineediting::pointsOf(object, context.library);
      if ((points == nullptr) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
          (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
      {
         stopDragging(context);
         return false;
      }
      const glm::mat4 to_world =
         context.document.scene().worldMatrix(object->id) * outlineediting::profileToObject(*object, context.library);
      const std::optional<glm::vec2> on_plane = planePoint(to_world, input);
      _edge_on = isEdgeOn(to_world, input);
      if (context.outline_point >= static_cast<int>(points->size()))
      {
         context.outline_point = -1;
      }

      if ((_dragging >= 0) && (input.left_released || !input.left_down))
      {
         stopDragging(context);
      }
      if (_dragging >= 0)
      {
         drag(context, *points, on_plane);
         return true;
      }

      _hover = input.hovered ? hoverAt(displayPoints(*object), to_world, input, on_plane) : Hover{};
      if (input.left_clicked)
      {
         click(context, *points, on_plane);
      }
      const bool typing = ImGui::GetIO().WantTextInput;
      if (!typing && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && outlineediting::remove(*points, context.outline_point))
      {
         context.outline_point = std::min(context.outline_point, static_cast<int>(points->size()) - 1);
         context.document.touch();
      }
      if (input.hovered)
      {
         context.hint =
            "Edit points: drag a point to move it | drag a round handle to bend | click the outline to add a point | "
            "Delete: remove the picked point | Esc or right-click: done";
      }
      return true;
   }

   void drawOverlay(EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   {
      SceneObject* object = context.document.scene().find(context.document.primary());
      const std::vector<glm::vec3>* points = outlineediting::pointsOf(object, context.library);
      if (points == nullptr)
      {
         return;
      }
      const glm::mat4 to_world =
         context.document.scene().worldMatrix(object->id) * outlineediting::profileToObject(*object, context.library);
      const auto toScreen = [&](const glm::vec2& at) { return input.toScreen(glm::vec3(to_world * glm::vec4(at, 0.0f, 1.0f))); };
      std::vector<std::optional<glm::vec2>> screen;
      const auto displayed = displayPoints(*object);
      for (const auto& point : displayed)
      {
         screen.push_back(toScreen(glm::vec2(point)));
      }
      const auto count = static_cast<int>(screen.size());
      // the control polygon, thin: the points are its corners
      for (int i = 0; i < count; ++i)
      {
         const auto& from = screen[static_cast<std::size_t>(i)];
         const auto& to = screen[static_cast<std::size_t>((i + 1) % count)];
         const bool between_handles = ((*points)[static_cast<std::size_t>(i)].z == outlinecurve::handle) &&
                                      ((*points)[static_cast<std::size_t>((i + 1) % count)].z == outlinecurve::handle);
         if (from && to && !between_handles)
         {
            draw.AddLine({from->x, from->y}, {to->x, to->y}, theme::color(theme::colors().text_dim, control_line_alpha), theme::px(1.0f));
         }
      }
      // the outline itself, where the surface is: through smooth points, inside rounded corners
      const auto segments = curveSegments(displayed);
      const auto side = [](const Segment& line, glm::vec2 p)
      {
         const auto d = line.b - line.a;
         return d.x * (p.y - line.a.y) - d.y * (p.x - line.a.x);
      };
      bool crossing = false;
      for (std::size_t i = 0; i < segments.size() && !crossing; ++i)
      {
         const auto& a = segments[i];
         for (std::size_t j = i + 2; j < segments.size(); ++j)
         {
            const auto& b = segments[j];
            if ((i != 0 || j + 1 != segments.size()) && side(a, b.a) * side(a, b.b) <= 0 && side(b, a.a) * side(b, a.b) <= 0 &&
                glm::all(
                   glm::lessThanEqual(glm::max(glm::min(a.a, a.b), glm::min(b.a, b.b)), glm::min(glm::max(a.a, a.b), glm::max(b.a, b.b)))
                ))
            {
               crossing = true;
               break;
            }
         }
      }
      if (crossing)
      {
         context.hint = "Outline crosses itself. Move the crossing edges apart to avoid surface seams.";
      }
      for (const Segment& segment : segments)
      {
         const auto from = toScreen(segment.a);
         const auto to = toScreen(segment.b);
         if (from && to)
         {
            const bool hovered = (_hover.segment == segment.edge);
            draw.AddLine(
               {from->x, from->y},
               {to->x, to->y},
               theme::color(hovered ? theme::colors().accent_hovered : theme::colors().warning, hovered ? 1.0f : 0.9f),
               theme::px(hovered ? hovered_line_thickness : line_thickness)
            );
         }
      }
      if ((_hover.segment >= 0) && _insert_preview)
      {
         if (const auto at = input.toScreen(glm::vec3(to_world * glm::vec4(_insert_preview->x, _insert_preview->y, 0.0f, 1.0f))))
         {
            draw.AddCircle(
               {at->x, at->y}, theme::px(insert_marker_radius), theme::color(theme::colors().accent_hovered), 0, theme::px(line_thickness)
            );
         }
      }
      for (int i = 0; i < count; ++i)
      {
         const auto& at = screen[static_cast<std::size_t>(i)];
         if (!at)
         {
            continue;
         }
         const bool picked = (i == context.outline_point);
         const float half = theme::px(handle_half_size) * ((_hover.point == i) ? 1.4f : 1.0f);
         const ImVec2 lo{at->x - half, at->y - half};
         const ImVec2 hi{at->x + half, at->y + half};
         if ((*points)[i].z == outlinecurve::handle)
         {
            // tangent handles are round, as in other vector editors; points stay square
            draw.AddCircleFilled({at->x, at->y}, half, theme::color(picked ? theme::colors().danger : theme::colors().accent));
            draw.AddCircle({at->x, at->y}, half, theme::color(theme::colors().app_background));
         }
         else
         {
            draw.AddRectFilled(lo, hi, theme::color(picked ? theme::colors().danger : theme::colors().text));
            draw.AddRect(lo, hi, theme::color(theme::colors().app_background));
         }
         const std::string label = std::to_string(i + 1);
         draw.AddText(
            {at->x + theme::px(label_offset), at->y - theme::px(label_offset) - ImGui::GetTextLineHeight()},
            theme::color(theme::colors().text),
            label.c_str()
         );
      }
      if (_edge_on)
      {
         const char* message =
            ICON_FA_TRIANGLE_EXCLAMATION "  The outline's plane is seen edge-on. Use \"Face outline\" in the Properties panel.";
         draw.AddText(
            {input.screen_origin.x + theme::px(12.0f), input.screen_origin.y + theme::px(40.0f)},
            theme::color(theme::colors().warning),
            message
         );
      }
   }

   void drawOptions(EditorContext& context)
   {
      SceneObject* object = context.document.scene().find(context.document.primary());
      std::vector<glm::vec3>* points = outlineediting::pointsOf(object, context.library);
      ImGui::TextWrapped(
         "Edit points: drag a point to move it, click the outline between two points to add one. Snap (S) moves in grid "
         "steps. The bright line is the outline the surface follows; the thin one joins the points. Tangent handles give "
         "the picked point two round handles: drag one to bend the outline; a smooth point turns the other with it. "
         "Smooth, rounding and exact values are in the point list below."
      );
      if (points == nullptr)
      {
         return;
      }
      const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
      const float width = (ImGui::GetContentRegionAvail().x - spacing) / 2.0f;
      ImGui::BeginDisabled((context.outline_point < 0) || (static_cast<int>(points->size()) <= min_list_points));
      if (ImGui::Button(ICON_FA_TRASH "  Delete point", {width, 0}) && outlineediting::remove(*points, context.outline_point))
      {
         context.outline_point = std::min(context.outline_point, static_cast<int>(points->size()) - 1);
         context.document.touch();
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
      {
         ImGui::SetTooltip("Remove the picked point (Delete); an outline keeps at least 3");
      }
      ImGui::SameLine(0, spacing);
      if (ImGui::Button(ICON_FA_EYE "  Face outline", {width, 0}))
      {
         context.commands.post(facingView(context, *object));
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
      {
         ImGui::SetTooltip("Switch to the view that looks straight at the outline's plane (Top for Extrude, Front for Revolve)");
      }
      drawTangentButton(context, *points);
   }

   /// \brief Tangent handles on or off for the picked point, so they are reachable without the point list.
   static void drawTangentButton(EditorContext& context, std::vector<glm::vec3>& points)
   {
      const int picked = context.outline_point;
      const bool point = (picked >= 0) && (picked < static_cast<int>(points.size())) &&
                         (points[static_cast<std::size_t>(picked)].z != outlinecurve::handle);
      const bool has = point && outlinetangents::hasTangents(points, picked);
      ImGui::BeginDisabled(!point);
      if (ImGui::Button(has ? ICON_FA_BEZIER_CURVE "  Remove tangent handles" : ICON_FA_BEZIER_CURVE "  Tangent handles", {-FLT_MIN, 0}))
      {
         const int index = has ? outlinetangents::removeTangents(points, picked) : outlinetangents::addTangents(points, picked);
         if (index >= 0)
         {
            context.outline_point = index;
            context.document.touch();
         }
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
      {
         ImGui::SetTooltip(
            point ? (has ? "Remove the picked point's handles: its edges turn straight and it becomes a corner"
                         : "Give the picked point two tangent handles in line; drag one to bend the outline there")
                  : "Click a point (a square, not a round handle) first"
         );
      }
   }

private:
   static std::optional<glm::vec2> planePoint(const glm::mat4& to_world, const ViewportInput& input)
   {
      const glm::mat4 to_plane = glm::inverse(to_world);
      const glm::vec3 origin = glm::vec3(to_plane * glm::vec4(input.ray_origin, 1.0f));
      const glm::vec3 direction = glm::vec3(to_plane * glm::vec4(input.ray_direction, 0.0f));
      if (std::abs(direction.z) < parallel_epsilon)
      {
         return std::nullopt;
      }
      const float t = -origin.z / direction.z;
      if (t < 0.0f)
      {
         return std::nullopt;
      }
      return glm::vec2(origin + direction * t);
   }

   static bool isEdgeOn(const glm::mat4& to_world, const ViewportInput& input)
   {
      const glm::vec3 normal = glm::normalize(glm::vec3(glm::transpose(glm::inverse(to_world)) * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
      return std::abs(glm::dot(normal, glm::normalize(input.ray_direction))) < edge_on_cosine;
   }

   static Command facingView(const EditorContext& context, const SceneObject& object)
   {
      const glm::mat4 to_world = context.document.scene().worldMatrix(object.id) * outlineediting::profileToObject(object, context.library);
      const glm::vec3 normal = glm::abs(glm::vec3(glm::transpose(glm::inverse(to_world)) * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
      if ((normal.z >= normal.x) && (normal.z >= normal.y))
      {
         return Command::ViewTop;
      }
      return (normal.y >= normal.x) ? Command::ViewFront : Command::ViewLeft;
   }

   glm::vec2 snapped(const EditorContext& context, glm::vec2 position) const
   {
      const float step = context.settings.grid_snap_mm;
      if (context.settings.snap_enabled && (step > 0.0f))
      {
         position = glm::round(position / step) * step;
      }
      return position;
   }

   Hover hoverAt(
      const std::vector<glm::vec3>& points,
      const glm::mat4& to_world,
      const ViewportInput& input,
      const std::optional<glm::vec2>& on_plane
   )
   {
      Hover hover;
      _insert_preview.reset();
      const glm::vec2 mouse = input.screen_origin + input.mouse;
      std::vector<std::optional<glm::vec2>> screen;
      float nearest = theme::px(handle_pick_radius);
      for (std::size_t i = 0; i < points.size(); ++i)
      {
         screen.push_back(input.toScreen(glm::vec3(to_world * glm::vec4(points[i].x, points[i].y, 0.0f, 1.0f))));
         if (screen.back() && (glm::length(*screen.back() - mouse) < nearest))
         {
            nearest = glm::length(*screen.back() - mouse);
            hover.point = static_cast<int>(i);
         }
      }
      if (hover.point >= 0)
      {
         return hover;
      }
      // near the drawn outline or near the control polygon: the new point goes where the mouse is on it.
      // A Bezier edge is only picked on its curve; its control points are handles, not places to insert.
      std::vector<Segment> segments = curveSegments(points);
      for (std::size_t i = 0; i < points.size(); ++i)
      {
         if ((points[i].z == outlinecurve::handle) || (points[(i + 1) % points.size()].z == outlinecurve::handle))
         {
            continue;
         }
         segments.push_back({glm::vec2(points[i]), glm::vec2(points[(i + 1) % points.size()]), static_cast<int>(i)});
      }
      nearest = theme::px(segment_pick_distance);
      for (const Segment& segment : segments)
      {
         const auto from = input.toScreen(glm::vec3(to_world * glm::vec4(segment.a, 0.0f, 1.0f)));
         const auto to = input.toScreen(glm::vec3(to_world * glm::vec4(segment.b, 0.0f, 1.0f)));
         if (!from || !to)
         {
            continue;
         }
         const glm::vec2 closest = closestOnSegment(mouse, *from, *to);
         const float distance = glm::length(closest - mouse);
         if (distance < nearest)
         {
            nearest = distance;
            hover.segment = segment.edge;
            const float span = glm::length(*to - *from);
            const float t = (span > 0.0f) ? (glm::length(closest - *from) / span) : 0.5f;
            _insert_preview = on_plane ? closestOnSegment(*on_plane, segment.a, segment.b) : (segment.a + (segment.b - segment.a) * t);
         }
      }
      return hover;
   }

   void click(EditorContext& context, std::vector<glm::vec3>& points, const std::optional<glm::vec2>& on_plane)
   {
      if (_hover.point >= 0)
      {
         context.outline_point = _hover.point;
         startDragging(context, points, on_plane);
      }
      else if ((_hover.segment >= 0) && _insert_preview && on_plane)
      {
         // The hover and the marker follow the Offset 2D outline, but points are stored on the raw outline.
         // Find the matching place on the raw edge, so the offset is not applied twice.
         const int count = static_cast<int>(points.size());
         const int segment = std::clamp(_hover.segment, 0, count - 1);
         const int next = (segment + 1) % count;
         const bool curved = points[static_cast<std::size_t>(next)].z == outlinecurve::handle;
         const glm::vec2 raw =
            curved
               ? *on_plane
               : snapped(
                    context,
                    closestOnSegment(
                       *on_plane, glm::vec2(points[static_cast<std::size_t>(segment)]), glm::vec2(points[static_cast<std::size_t>(next)])
                    )
                 );
         const int index = outlineediting::insertAt(points, segment, raw);
         if (index >= 0)
         {
            context.outline_point = index;
            context.document.touch();
            startDragging(context, points, on_plane);
         }
      }
      else
      {
         context.outline_point = -1;
      }
   }

   void startDragging(EditorContext& context, const std::vector<glm::vec3>& points, const std::optional<glm::vec2>& on_plane)
   {
      _dragging = context.outline_point;
      _grab_offset = on_plane ? (glm::vec2(points[static_cast<std::size_t>(_dragging)]) - *on_plane) : glm::vec2(0.0f);
      context.tool_busy = true;
   }

   void drag(EditorContext& context, std::vector<glm::vec3>& points, const std::optional<glm::vec2>& on_plane)
   {
      if (!on_plane || (_dragging >= static_cast<int>(points.size())))
      {
         return;
      }
      glm::vec3& point = points[static_cast<std::size_t>(_dragging)];
      const glm::vec2 target = snapped(context, *on_plane + _grab_offset);
      if ((target.x != point.x) || (target.y != point.y))
      {
         // a point carries its own handles along; a moved handle turns its smooth point's other handle with it
         outlinetangents::movePoint(points, _dragging, target);
         outlinetangents::followHandle(points, _dragging);
         context.document.touch();
      }
   }

   void stopDragging(EditorContext& context)
   {
      if (_dragging >= 0)
      {
         context.tool_busy = false;
      }
      _dragging = -1;
   }

   int _dragging = -1;
   glm::vec2 _grab_offset{0.0f};
   Hover _hover;
   std::optional<glm::vec2> _insert_preview;
   bool _edge_on = false;
};
}  // namespace

namespace outlineediting
{
std::vector<glm::vec3>* pointsOf(SceneObject* object, const NodeLibrary& library)
{
   if ((object == nullptr) || (object->kind != SceneObject::Kind::Shape))
   {
      return nullptr;
   }
   const NodeType* type = library.find(object->shape.type_id);
   return ((type != nullptr) && (type->pointListIndex() >= 0)) ? &object->shape.points : nullptr;
}

glm::mat4 profileToObject(const SceneObject& object, const NodeLibrary& library)
{
   float twist = 0.0f;
   for (const NodeInstance& modifier : std::views::reverse(object.modifiers))
   {
      const NodeType* type = library.find(modifier.type_id);
      if ((type == nullptr) || !modifier.enabled)
      {
         continue;
      }
      const auto value = [&](const char* name)
      {
         const int index = type->parameterIndex(name);
         return ((index >= 0) && (index < static_cast<int>(modifier.values.size()))) ? modifier.values[static_cast<std::size_t>(index)].x
                                                                                     : 0.0f;
      };
      if (type->id == "twist")
      {
         twist += glm::radians(value("angle")) / std::max(value("height"), 0.001f);
      }
      if (!type->isLift())
      {
         continue;
      }
      if ((type->id == "revolve") || (type->id == "helix_sweep") || (type->id == "growing_spiral"))
      {
         // profile x runs away from the axis along +X, profile y up along Z
         const float offset = value((type->id == "helix_sweep") ? "radius" : "axis_offset");
         glm::mat4 matrix(0.0f);
         matrix[0] = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
         matrix[1] = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
         matrix[2] = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
         matrix[3] = glm::vec4(offset, 0.0f, 0.0f, 1.0f);
         return matrix;
      }
      if ((type->id == "extrude") && (value("taper") == 0.0f))
      {
         // on the top face, which is what a view from above shows; a centred extrusion has it at half the height
         const float top = (value("centred") != 0.0f) ? (0.5f * value("height")) : value("height");
         return glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, top)), twist * top, glm::vec3(0, 0, 1));
      }
      break;
   }
   return glm::mat4(1.0f);
}

int insertAfter(std::vector<glm::vec3>& points, int index)
{
   if (points.empty())
   {
      return -1;
   }
   return outlinecurve::insertHalfway(points, std::clamp(index, 0, static_cast<int>(points.size()) - 1));
}

int insertAt(std::vector<glm::vec3>& points, int index, const glm::vec2& position)
{
   if (points.empty())
   {
      return -1;
   }
   return outlinecurve::insertOnEdge(points, index, position);
}

bool remove(std::vector<glm::vec3>& points, int index)
{
   if ((index < 0) || (index >= static_cast<int>(points.size())) || (static_cast<int>(points.size()) <= min_list_points))
   {
      return false;
   }
   points.erase(points.begin() + index);
   return true;
}

int moveInOrder(std::vector<glm::vec3>& points, int index, int step)
{
   const int target = index + step;
   if ((index < 0) || (target < 0) || (target >= static_cast<int>(points.size())))
   {
      return index;
   }
   std::swap(points[static_cast<std::size_t>(index)], points[static_cast<std::size_t>(target)]);
   return target;
}

void addEditPointsTool(EditorExtensions& extensions)
{
   auto tool = std::make_shared<EditPointsTool>();
   ViewportToolExtension extension;
   extension.id = edit_points_tool_id;
   extension.name = "Edit points";
   extension.icon = ICON_FA_DRAW_POLYGON;
   extension.tooltip = "Drag the outline's points; click the outline between two points to add one";
   // The Properties panel of an outline starts it; a toolbar button would do nothing for other shapes.
   extension.started_by_panel = true;
   extension.owns_delete_key = true;
   extension.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   extension.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   extension.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(extension));
}
}  // namespace outlineediting
