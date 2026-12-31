#include "editor/skeletonediting.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/matrix.hpp>
#include <memory>
#include <optional>
#include <string>

#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float drag_threshold = 4.0f;  // pixels the mouse moves before a press on a ball grows a child
constexpr float ring_pick_distance = 6.0f;
constexpr float line_thickness = 1.5f;
constexpr float picked_thickness = 2.5f;
constexpr float ball_fill_alpha = 0.12f;
constexpr float ball_line_alpha = 0.75f;
constexpr float link_alpha = 0.8f;
constexpr float label_offset = 4.0f;
constexpr float child_radius_share = 0.7f;  // a new ball is this much of its parent's size
constexpr float min_screen_distance = 1.0f;
constexpr float max_visible_rows = 10.0f;
constexpr float number_column_width = 24.0f;
constexpr float parent_column_width = 40.0f;
constexpr int circle_segments = 32;
constexpr float rotation_speed_degrees = 0.5f;  // joint turn field change per pixel of mouse drag

/// \brief what a drag on a ball does.
enum class Mode
{
   Grow,    //!< pulls a new child ball out of the ball
   Move,    //!< moves the ball on the view plane
   Radius,  //!< makes the ball larger or smaller
   Pose,    //!< swings the ball about its parent by turning the parent's joint
};

/// \brief what the tool and the Properties panel share: the picked ball, the drag mode and symmetry.
struct EditState
{
   int object_id = -1;
   int picked = -1;
   Mode mode = Mode::Grow;
   bool symmetry = true;
};

EditState& state()
{
   static EditState shared;
   return shared;
}

/// \brief returns the picked ball of this object, -1 when none (or when another object was picked before).
int pickedBall(int object_id, const std::vector<SkeletonBall>& balls)
{
   EditState& edit = state();
   if ((edit.object_id != object_id) || (edit.picked >= static_cast<int>(balls.size())))
   {
      edit.object_id = object_id;
      edit.picked = -1;
   }
   return edit.picked;
}

void pick(int object_id, int ball)
{
   state().object_id = object_id;
   state().picked = ball;
}

/// \brief how much the object's matrix scales lengths, on average.
float matrixScale(const glm::mat4& matrix)
{
   return std::cbrt(std::abs(glm::determinant(glm::mat3(matrix))));
}

glm::vec3 snapped(const EditorContext& context, glm::vec3 position)
{
   const float step = context.settings.grid_snap_mm;
   if (context.settings.snap_enabled && (step > 0.0f))
   {
      position = glm::round(position / step) * step;
   }
   return position;
}

glm::vec3 mirrored(const glm::vec3& position)
{
   return {-position.x, position.y, position.z};
}

/// \brief removes a ball, and its mirror image too when symmetry is on; returns the ball to pick next.
int removeWithMirror(std::vector<SkeletonBall>& balls, int index)
{
   const int mirror = state().symmetry ? skeleton::mirrorOf(balls, index) : -1;
   int parent = balls[static_cast<std::size_t>(index)].parent;
   if ((mirror >= 0) && (mirror != index) && (static_cast<int>(balls.size()) > 2))
   {
      parent -= (mirror < parent) ? 1 : 0;
      skeleton::removeBall(balls, std::max(index, mirror));
      skeleton::removeBall(balls, std::min(index, mirror));
   }
   else if (!skeleton::removeBall(balls, index))
   {
      return index;
   }
   return std::min(parent, static_cast<int>(balls.size()) - 1);
}

/// \brief adds a child next to a ball, pointing away from that ball's parent (or up), and its mirror image when
/// symmetry is on; returns the new ball's index or -1.
int addChildNextTo(std::vector<SkeletonBall>& balls, int parent)
{
   if ((parent < 0) || (parent >= static_cast<int>(balls.size())))
   {
      return -1;
   }
   const SkeletonBall& from = balls[static_cast<std::size_t>(parent)];
   glm::vec3 direction(0.0f, 0.0f, 1.0f);
   if (from.parent >= 0)
   {
      const glm::vec3 away = from.position - balls[static_cast<std::size_t>(from.parent)].position;
      direction = (glm::length(away) > 0.0f) ? glm::normalize(away) : direction;
   }
   const float radius = from.radius * child_radius_share;
   const glm::vec3 position = from.position + direction * (from.radius + radius);
   const int mirror_parent = state().symmetry ? skeleton::mirrorOf(balls, parent) : -1;
   const int child = skeleton::addChild(balls, parent, position, radius);
   if ((child >= 0) && (mirror_parent >= 0) && (skeleton::mirrorOf(balls, child) != child))
   {
      skeleton::addChild(balls, mirror_parent, mirrored(position), radius);
   }
   return child;
}

/// \brief Edit balls: the skeleton's balls and links over the model. Press on a ball and drag to grow a child, move
/// the ball or change its size, depending on the mode (Ctrl: move, Shift: size, whatever the mode). The ring around
/// the picked ball always sizes it. Delete removes the picked ball.
class EditBallsTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      SceneObject* object = context.document.scene().find(context.document.primary());
      std::vector<SkeletonBall>* balls = skeletonediting::ballsOf(object, context.library);
      if ((balls == nullptr) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
          (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
      {
         stopDragging(context);
         return false;
      }
      const glm::mat4 to_world = context.document.scene().worldMatrix(object->id);
      const int picked = pickedBall(object->id, *balls);
      // the balls show and are picked where the pose puts them
      const std::vector<SkeletonBall> shown = skeleton::posed(*balls);

      if ((_drag != Drag::None) && (input.left_released || !input.left_down))
      {
         stopDragging(context);
      }
      if (_drag != Drag::None)
      {
         drag(context, *object, *balls, shown, to_world, input);
         return true;
      }

      _hover_ball = input.hovered ? ballAt(shown, to_world, input) : -1;
      _hover_ring = input.hovered && (picked >= 0) && onRing(shown, picked, to_world, input);
      if (input.left_clicked)
      {
         press(context, *object, *balls, shown, to_world, input);
      }
      const bool typing = ImGui::GetIO().WantTextInput;
      if (!typing && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && (picked >= 0))
      {
         pick(object->id, removeWithMirror(*balls, picked));
         context.document.touch();
      }
      if (input.hovered)
      {
         context.hint =
            "Edit balls: drag a ball to grow a child (Grow), move it (Ctrl), size it (Shift, or drag the ring) or swing it (Pose) | "
            "click: pick | Delete: remove the picked ball | Esc or right-click: done";
      }
      return true;
   }

   void drawOverlay(EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   {
      SceneObject* object = context.document.scene().find(context.document.primary());
      const std::vector<SkeletonBall>* rest = skeletonediting::ballsOf(object, context.library);
      if (rest == nullptr)
      {
         return;
      }
      const std::vector<SkeletonBall> posed_balls = skeleton::posed(*rest);
      const std::vector<SkeletonBall>* balls = &posed_balls;
      const glm::mat4 to_world = context.document.scene().worldMatrix(object->id);
      const int picked = pickedBall(object->id, *balls);
      for (const SkeletonBall& ball : *balls)
      {
         if (ball.parent < 0)
         {
            continue;
         }
         const auto from = input.toScreen(glm::vec3(to_world * glm::vec4((*balls)[static_cast<std::size_t>(ball.parent)].position, 1.0f)));
         const auto to = input.toScreen(glm::vec3(to_world * glm::vec4(ball.position, 1.0f)));
         if (from && to)
         {
            draw.AddLine(
               {from->x, from->y}, {to->x, to->y}, theme::color(theme::colors().accent_hovered, link_alpha), theme::px(line_thickness)
            );
         }
      }
      for (int i = 0; i < static_cast<int>(balls->size()); ++i)
      {
         const auto circle = screenCircle(*balls, i, to_world, input);
         if (!circle)
         {
            continue;
         }
         const ImVec2 centre{circle->x, circle->y};
         const bool is_picked = (i == picked);
         const bool hovered = (i == _hover_ball);
         const ImVec4& tint = is_picked ? theme::colors().danger : (hovered ? theme::colors().accent_hovered : theme::colors().text);
         draw.AddCircleFilled(centre, circle->z, theme::color(tint, ball_fill_alpha), circle_segments);
         draw.AddCircle(
            centre,
            circle->z,
            theme::color(tint, (is_picked && _hover_ring) ? 1.0f : ball_line_alpha),
            circle_segments,
            theme::px(
               (is_picked && (_hover_ring || (_drag == Drag::Radius))) ? 2.0f * picked_thickness
                                                                       : (is_picked ? picked_thickness : line_thickness)
            )
         );
         draw.AddCircleFilled(centre, theme::px(2.0f), theme::color(tint));
         const std::string label = std::to_string(i + 1);
         draw.AddText(
            {centre.x + theme::px(label_offset), centre.y + theme::px(label_offset)}, theme::color(theme::colors().text), label.c_str()
         );
      }
   }

   void drawOptions(EditorContext& context)
   {
      ImGui::TextWrapped(
         "Edit balls: press on a ball and drag. Grow pulls a new child ball out of it, Move moves it on the view plane, "
         "Radius sizes it, Pose swings it about its parent by turning the parent's joint. Ctrl moves and Shift sizes in any "
         "mode; the ring around the picked ball always sizes it. Exact values, the mode and symmetry are in the ball list "
         "below."
      );
   }

private:
   enum class Drag
   {
      None,
      Pending,  //!< pressed on a ball in Grow mode; becomes Grow once the mouse moves
      Grow,
      Move,
      Radius,
      Pose,
   };

   /// \brief the ball's centre and radius on the screen (x, y, radius in pixels).
   static std::optional<glm::vec3>
   screenCircle(const std::vector<SkeletonBall>& balls, int index, const glm::mat4& to_world, const ViewportInput& input)
   {
      const SkeletonBall& ball = balls[static_cast<std::size_t>(index)];
      const glm::vec3 centre = glm::vec3(to_world * glm::vec4(ball.position, 1.0f));
      const float radius = ball.radius * matrixScale(to_world);
      const glm::vec3 side = screenRight(input);
      const auto at = input.toScreen(centre);
      const auto edge = input.toScreen(centre + side * radius);
      if (!at || !edge)
      {
         return std::nullopt;
      }
      return glm::vec3(*at, std::max(glm::length(*edge - *at), min_screen_distance));
   }

   /// \brief returns the world direction that points right on the screen, as a unit vector.
   static glm::vec3 screenRight(const ViewportInput& input)
   {
      const glm::mat4 to_world = glm::inverse(input.view_projection);
      const auto unproject = [&](float x)
      {
         const glm::vec4 point = to_world * glm::vec4(x, 0.0f, 0.5f, 1.0f);
         return glm::vec3(point) / point.w;
      };
      const glm::vec3 right = unproject(1.0f) - unproject(0.0f);
      return (glm::length(right) > 0.0f) ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
   }

   /// \brief returns the nearest ball the mouse ray hits, or -1.
   static int ballAt(const std::vector<SkeletonBall>& balls, const glm::mat4& to_world, const ViewportInput& input)
   {
      int nearest = -1;
      float nearest_t = FLT_MAX;
      for (int i = 0; i < static_cast<int>(balls.size()); ++i)
      {
         if (const auto t = hitBall(balls[static_cast<std::size_t>(i)], to_world, input); t && (*t < nearest_t))
         {
            nearest_t = *t;
            nearest = i;
         }
      }
      return nearest;
   }

   /// \brief returns where along the mouse ray it enters the ball, or nothing.
   static std::optional<float> hitBall(const SkeletonBall& ball, const glm::mat4& to_world, const ViewportInput& input)
   {
      const glm::vec3 centre = glm::vec3(to_world * glm::vec4(ball.position, 1.0f));
      const float radius = ball.radius * matrixScale(to_world);
      const glm::vec3 direction = glm::normalize(input.ray_direction);
      const glm::vec3 offset = input.ray_origin - centre;
      const float b = glm::dot(offset, direction);
      const float c = glm::dot(offset, offset) - radius * radius;
      const float discriminant = b * b - c;
      if (discriminant < 0.0f)
      {
         return std::nullopt;
      }
      const float t = -b - std::sqrt(discriminant);
      return (t >= 0.0f) ? std::optional<float>(t) : std::nullopt;
   }

   bool onRing(const std::vector<SkeletonBall>& balls, int index, const glm::mat4& to_world, const ViewportInput& input) const
   {
      const auto circle = screenCircle(balls, index, to_world, input);
      if (!circle)
      {
         return false;
      }
      const glm::vec2 mouse = input.screen_origin + input.mouse;
      return std::abs(glm::length(mouse - glm::vec2(*circle)) - circle->z) < theme::px(ring_pick_distance);
   }

   /// \brief returns where the mouse ray meets the plane through point that faces the camera.
   static std::optional<glm::vec3> viewPlanePoint(const glm::vec3& point, const ViewportInput& input)
   {
      const glm::vec3 normal = glm::normalize(input.ray_direction);
      const float along = glm::dot(input.ray_direction, normal);
      if (std::abs(along) < 1e-6f)
      {
         return std::nullopt;
      }
      const float t = glm::dot(point - input.ray_origin, normal) / along;
      return input.ray_origin + input.ray_direction * t;
   }

   void press(
      EditorContext& context,
      SceneObject& object,
      std::vector<SkeletonBall>& balls,
      const std::vector<SkeletonBall>& shown,
      const glm::mat4& to_world,
      const ViewportInput& input
   )
   {
      const int picked = pickedBall(object.id, balls);
      _press_mouse = input.screen_origin + input.mouse;
      if (_hover_ring && (picked >= 0))
      {
         startRadius(context, balls, shown, picked, to_world, input);
         return;
      }
      if (_hover_ball < 0)
      {
         pick(object.id, -1);
         return;
      }
      const int index = _hover_ball;
      pick(object.id, index);
      _ball = index;
      _mirror = state().symmetry ? skeleton::mirrorOf(balls, index) : -1;
      const Mode mode = input.ctrl ? Mode::Move : (input.shift ? Mode::Radius : state().mode);
      if (mode == Mode::Radius)
      {
         startRadius(context, balls, shown, index, to_world, input);
         return;
      }
      const glm::vec3 centre = glm::vec3(to_world * glm::vec4(shown[static_cast<std::size_t>(index)].position, 1.0f));
      if (mode == Mode::Pose)
      {
         startPose(context, balls, shown, index, centre);
         if (_drag == Drag::Pose)
         {
            pick(object.id, _ball);  // the list shows the joint that turns
         }
         return;
      }
      if (mode == Mode::Move)
      {
         _drag = Drag::Move;
         _plane_point = centre;
         const auto on_plane = viewPlanePoint(centre, input);
         _grab_offset = on_plane ? (centre - *on_plane) : glm::vec3(0.0f);
         context.tool_busy = true;
         return;
      }
      // Grow: the child starts where the ray enters the ball, and follows the mouse on the view plane through there
      const float t = hitBall(shown[static_cast<std::size_t>(index)], to_world, input).value_or(0.0f);
      _plane_point = input.ray_origin + glm::normalize(input.ray_direction) * t;
      _grab_offset = glm::vec3(0.0f);
      _drag = Drag::Pending;
      context.tool_busy = true;
   }

   /// \brief Pose: a drag on a ball turns its parent's joint, so the ball swings about the parent towards the mouse.
   void startPose(
      EditorContext& context,
      const std::vector<SkeletonBall>& balls,
      const std::vector<SkeletonBall>& shown,
      int index,
      const glm::vec3& centre
   )
   {
      const int joint = balls[static_cast<std::size_t>(index)].parent;
      if (joint < 0)
      {
         return;  // the root has nothing to swing about: move the object instead
      }
      const auto j = static_cast<std::size_t>(joint);
      const int above = balls[j].parent;
      _ball = joint;
      _mirror = state().symmetry ? skeleton::mirrorOf(balls, joint) : -1;
      _plane_point = centre;
      _pose_from = shown[static_cast<std::size_t>(index)].position - shown[j].position;
      _pose_above = (above >= 0) ? skeleton::jointFrame(balls, above) : glm::mat3(1.0f);
      _pose_start = skeleton::rotationMatrix(balls[j].rotation_degrees);
      _drag = Drag::Pose;
      context.tool_busy = true;
   }

   /// \brief turns the joint so the swung ball points at the mouse on the view plane.
   void dragPose(
      EditorContext& context,
      std::vector<SkeletonBall>& balls,
      const std::vector<SkeletonBall>& shown,
      const glm::mat4& to_world,
      const ViewportInput& input
   )
   {
      const auto on_plane = viewPlanePoint(_plane_point, input);
      if (!on_plane || (glm::length(_pose_from) <= 0.0f))
      {
         return;
      }
      const glm::vec3 pivot = shown[static_cast<std::size_t>(_ball)].position;
      const glm::vec3 to = glm::vec3(glm::inverse(to_world) * glm::vec4(*on_plane, 1.0f)) - pivot;
      if (glm::length(to) <= 0.0f)
      {
         return;
      }
      // the ball's whole branch turns by swing, in the object's space; the joint's own rotation takes it
      const glm::mat3 swing = glm::mat3_cast(glm::rotation(glm::normalize(_pose_from), glm::normalize(to)));
      const glm::mat3 joint = glm::transpose(_pose_above) * swing * _pose_above * _pose_start;
      SkeletonBall& ball = balls[static_cast<std::size_t>(_ball)];
      const glm::vec3 degrees = skeleton::eulerDegrees(joint, ball.rotation_degrees);
      if (degrees == ball.rotation_degrees)
      {
         return;
      }
      ball.rotation_degrees = degrees;
      if ((_mirror >= 0) && (_mirror != _ball) && (_mirror < static_cast<int>(balls.size())))
      {
         // the mirror image across X = 0 turns the other way about Y and Z
         balls[static_cast<std::size_t>(_mirror)].rotation_degrees = {degrees.x, -degrees.y, -degrees.z};
      }
      context.document.touch();
   }

   void startRadius(
      EditorContext& context,
      const std::vector<SkeletonBall>& balls,
      const std::vector<SkeletonBall>& shown,
      int index,
      const glm::mat4& to_world,
      const ViewportInput& input
   )
   {
      const auto circle = screenCircle(shown, index, to_world, input);
      _ball = index;
      _mirror = state().symmetry ? skeleton::mirrorOf(balls, index) : -1;
      _start_radius = balls[static_cast<std::size_t>(index)].radius;
      _start_pixels = circle ? circle->z : 0.0f;
      _start_distance = circle ? glm::length(_press_mouse - glm::vec2(*circle)) : 0.0f;
      _drag = Drag::Radius;
      context.tool_busy = true;
   }

   void drag(
      EditorContext& context,
      SceneObject& object,
      std::vector<SkeletonBall>& balls,
      const std::vector<SkeletonBall>& shown,
      const glm::mat4& to_world,
      const ViewportInput& input
   )
   {
      const glm::vec2 mouse = input.screen_origin + input.mouse;
      if (_drag == Drag::Pose)
      {
         if ((_ball >= 0) && (_ball < static_cast<int>(balls.size())))
         {
            dragPose(context, balls, shown, to_world, input);
         }
         return;
      }
      if (_drag == Drag::Pending)
      {
         if (glm::length(mouse - _press_mouse) < theme::px(drag_threshold))
         {
            return;
         }
         startGrowing(context, object, balls, to_world);
         return;  // the next frame sees the new ball in the pose
      }
      if ((_ball < 0) || (_ball >= static_cast<int>(balls.size())))
      {
         return;
      }
      SkeletonBall& ball = balls[static_cast<std::size_t>(_ball)];
      SkeletonBall* mirror =
         ((_mirror >= 0) && (_mirror < static_cast<int>(balls.size()))) ? &balls[static_cast<std::size_t>(_mirror)] : nullptr;
      if (_drag == Drag::Radius)
      {
         const auto circle = screenCircle(shown, _ball, to_world, input);
         if (!circle)
         {
            return;
         }
         const float radius =
            skeleton::draggedRadius(_start_radius, _start_pixels, _start_distance, glm::length(mouse - glm::vec2(*circle)));
         if (radius != ball.radius)
         {
            ball.radius = radius;
            if (mirror != nullptr)
            {
               mirror->radius = radius;
            }
            context.document.touch();
         }
         return;
      }
      const auto on_plane = viewPlanePoint(_plane_point, input);
      if (!on_plane)
      {
         return;
      }
      // the mouse moves the ball where the pose shows it; the stored position is the one before the pose
      glm::vec3 position = skeleton::restPosition(
         balls, _ball, snapped(context, glm::vec3(glm::inverse(to_world) * glm::vec4(*on_plane + _grab_offset, 1.0f)))
      );
      if (mirror == &ball)
      {
         position.x = 0.0f;  // a ball on the mirror plane stays on it
      }
      if (position != ball.position)
      {
         ball.position = position;
         if ((mirror != nullptr) && (mirror != &ball))
         {
            mirror->position = mirrored(position);
         }
         context.document.touch();
      }
   }

   void startGrowing(EditorContext& context, SceneObject& object, std::vector<SkeletonBall>& balls, const glm::mat4& to_world)
   {
      const int parent = _ball;
      const glm::vec3 start = glm::vec3(glm::inverse(to_world) * glm::vec4(_plane_point, 1.0f));
      const float radius = balls[static_cast<std::size_t>(parent)].radius * child_radius_share;
      const int mirror_parent = state().symmetry ? skeleton::mirrorOf(balls, parent) : -1;
      _ball = skeleton::addChild(balls, parent, start, radius);
      if (_ball >= 0)
      {
         balls[static_cast<std::size_t>(_ball)].position = skeleton::restPosition(balls, _ball, start);
      }
      _mirror = -1;
      if ((_ball >= 0) && (mirror_parent >= 0) && (skeleton::mirrorOf(balls, _ball) != _ball))
      {
         _mirror = skeleton::addChild(balls, mirror_parent, mirrored(balls[static_cast<std::size_t>(_ball)].position), radius);
      }
      _drag = (_ball >= 0) ? Drag::Grow : Drag::None;
      pick(object.id, (_ball >= 0) ? _ball : parent);
      context.document.touch();
   }

   void stopDragging(EditorContext& context)
   {
      if (_drag != Drag::None)
      {
         context.tool_busy = false;
      }
      _drag = Drag::None;
      _ball = -1;
      _mirror = -1;
   }

   Drag _drag = Drag::None;
   int _ball = -1;    //!< the ball being dragged
   int _mirror = -1;  //!< its mirror image that follows it, the ball itself on the mirror plane, -1 for none
   int _hover_ball = -1;
   bool _hover_ring = false;
   glm::vec2 _press_mouse{0.0f};
   glm::vec3 _plane_point{0.0f};  //!< world point the drag plane goes through
   glm::vec3 _grab_offset{0.0f};
   float _start_radius = 0.0f;
   float _start_pixels = 0.0f;  //!< Radius: the ball's radius on the screen when the drag began
   float _start_distance = 1.0f;
   glm::vec3 _pose_from{0.0f};   //!< Pose: from the joint to the swung ball when the drag started, object space
   glm::mat3 _pose_above{1.0f};  //!< Pose: the turn of the joints above the turned one
   glm::mat3 _pose_start{1.0f};  //!< Pose: the turned joint's own rotation when the drag started
};

/// \brief the button that switches Edit balls on and off, highlighted while it runs.
void drawToolButton(EditorContext& context)
{
   const bool active = (context.active_tool == skeletonediting::edit_balls_tool_id);
   if (active)
   {
      ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().accent_hovered);
   }
   if (ImGui::Button(ICON_FA_CIRCLE_NODES "  Edit balls in the viewport", {-FLT_MIN, 0}))
   {
      context.active_tool = active ? std::string() : std::string(skeletonediting::edit_balls_tool_id);
   }
   if (active)
   {
      ImGui::PopStyleColor(2);
   }
   widgets::tooltip("Show the balls over the model: drag a ball to grow a child, move it or size it");
}

void drawModeChoice()
{
   EditState& edit = state();
   const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
   const float width = (ImGui::GetContentRegionAvail().x - 3.0f * spacing) / 4.0f;
   const auto option = [&](const char* label, Mode mode, const char* tip)
   {
      const bool active = (edit.mode == mode);
      if (active)
      {
         ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
         ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().accent_hovered);
      }
      if (ImGui::Button(label, {width, 0}))
      {
         edit.mode = mode;
      }
      if (active)
      {
         ImGui::PopStyleColor(2);
      }
      widgets::tooltip(tip);
   };
   option(ICON_FA_CODE_BRANCH "  Grow", Mode::Grow, "Drag a ball: pull a new child ball out of it");
   ImGui::SameLine(0, spacing);
   option(ICON_FA_UP_DOWN_LEFT_RIGHT "  Move", Mode::Move, "Drag a ball: move it on the view plane (Ctrl in any mode)");
   ImGui::SameLine(0, spacing);
   option(ICON_FA_CIRCLE_DOT "  Radius", Mode::Radius, "Drag a ball: make it larger or smaller (Shift in any mode, or drag its ring)");
   ImGui::SameLine(0, spacing);
   option(
      ICON_FA_PERSON_WALKING "  Pose",
      Mode::Pose,
      "Drag a ball: swing it about its parent. The parent's joint turns, and everything hanging from it follows.\n"
      "Set a key in the Timeline to animate the pose."
   );
   ImGui::Checkbox("X symmetry", &edit.symmetry);
   widgets::tooltip(
      "Mirror across the object's X = 0 plane: a ball grown from a mirrored ball gets a mirrored twin, and moving, sizing\n"
      "or deleting a ball does the same to its twin. A ball on the plane stays on it."
   );
}

/// \brief one row: the ball's number (click to pick it), its parent, position and radius.
bool drawRow(EditorContext& context, int object_id, int index, SkeletonBall& ball, int picked)
{
   const DisplayUnit unit = context.settings.display_unit;
   bool changed = false;
   ImGui::TableNextRow();
   ImGui::PushID(index);
   ImGui::TableNextColumn();
   ImGui::AlignTextToFramePadding();
   const std::string number = std::to_string(index + 1);
   if (ImGui::Selectable(number.c_str(), picked == index))
   {
      pick(object_id, index);
   }
   ImGui::TableNextColumn();
   ImGui::AlignTextToFramePadding();
   if (ball.parent >= 0)
   {
      ImGui::Text("%d", ball.parent + 1);
   }
   else
   {
      ImGui::TextDisabled("root");
   }
   widgets::tooltip("The ball this one hangs from");
   ImGui::TableNextColumn();
   ImGui::SetNextItemWidth(-FLT_MIN);
   changed = widgets::lengthValue("##position", &ball.position.x, 3, unit, -FLT_MAX, FLT_MAX) || changed;
   widgets::tooltip("Centre of the ball in the object's space\nDrag to change, Ctrl+click to type.");
   if (changed || ImGui::IsItemActivated())
   {
      pick(object_id, index);
   }
   ImGui::TableNextColumn();
   ImGui::SetNextItemWidth(-FLT_MIN);
   const bool sized = widgets::lengthValue("##radius", &ball.radius, 1, unit, skeleton::min_radius, FLT_MAX);
   widgets::tooltip("Radius of the ball");
   if (sized || ImGui::IsItemActivated())
   {
      pick(object_id, index);
   }
   ImGui::PopID();
   return changed || sized;
}
/// \brief the picked ball's joint turn, which turns the balls hanging from it, and a button that clears the pose.
bool drawPose(std::vector<SkeletonBall>& balls, int picked)
{
   SkeletonBall& ball = balls[static_cast<std::size_t>(picked)];
   widgets::rowLabel("Joint turn");
   widgets::NumberSpec rotation;
   rotation.format = "%.1f\xc2\xb0";
   rotation.speed = rotation_speed_degrees;
   rotation.step = stepSize(ParameterUnit::Angle, -FLT_MAX, FLT_MAX, 0.0f, widgets::stepSnap());
   bool changed = widgets::numberValue("##joint", &ball.rotation_degrees.x, 3, rotation);
   widgets::tooltip(
      "Pose: turns the balls hanging from the picked ball about it, in degrees around X, then Y, then Z.\n"
      "The stored positions stay as they are; Pose mode in the viewport sets this by dragging a child."
   );
   ImGui::BeginDisabled(!skeleton::isPosed(balls));
   if (ImGui::Button(ICON_FA_ROTATE_LEFT "  Clear pose", {-FLT_MIN, 0}))
   {
      for (SkeletonBall& entry : balls)
      {
         entry.rotation_degrees = glm::vec3(0.0f);
      }
      changed = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Turn every joint back to zero");
   return changed;
}
}  // namespace

namespace skeletonediting
{
std::vector<SkeletonBall>* ballsOf(SceneObject* object, const NodeLibrary& library)
{
   if ((object == nullptr) || (object->kind != SceneObject::Kind::Shape))
   {
      return nullptr;
   }
   const NodeType* type = library.find(object->shape.type_id);
   return ((type != nullptr) && (type->ballListIndex() >= 0)) ? &object->shape.balls : nullptr;
}

bool drawList(EditorContext& context, const ParameterSpec& spec, std::vector<SkeletonBall>& balls)
{
   const int object_id = context.document.primary();
   ImGui::PushID(spec.name.c_str());
   drawToolButton(context);
   drawModeChoice();
   const int picked = pickedBall(object_id, balls);

   bool changed = false;
   const float row_height = ImGui::GetFrameHeightWithSpacing();
   const float rows = std::min(static_cast<float>(balls.size()) + 1.0f, max_visible_rows);
   const ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
   if (ImGui::BeginTable("##balls", 4, flags, {0.0f, rows * row_height}))
   {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, theme::px(number_column_width));
      ImGui::TableSetupColumn("Parent", ImGuiTableColumnFlags_WidthFixed, theme::px(parent_column_width));
      ImGui::TableSetupColumn("X, Y, Z", ImGuiTableColumnFlags_WidthStretch, 3.0f);
      ImGui::TableSetupColumn("Radius", ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableHeadersRow();
      for (int i = 0; i < static_cast<int>(balls.size()); ++i)
      {
         changed = drawRow(context, object_id, i, balls[static_cast<std::size_t>(i)], picked) || changed;
      }
      ImGui::EndTable();
   }

   if (picked >= 0)
   {
      changed = drawPose(balls, picked) || changed;
   }

   const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
   const float width = (ImGui::GetContentRegionAvail().x - spacing) / 2.0f;
   ImGui::BeginDisabled((picked < 0) || (static_cast<int>(balls.size()) >= max_skeleton_balls));
   if (ImGui::Button(ICON_FA_PLUS "  Add child", {width, 0}))
   {
      const int child = addChildNextTo(balls, picked);
      if (child >= 0)
      {
         pick(object_id, child);
         changed = true;
      }
   }
   ImGui::EndDisabled();
   widgets::tooltip("Add a ball that hangs from the picked one, pointing away from its parent");
   ImGui::SameLine(0, spacing);
   ImGui::BeginDisabled((picked < 0) || (static_cast<int>(balls.size()) <= min_skeleton_balls));
   if (ImGui::Button(ICON_FA_TRASH "  Delete", {width, 0}))
   {
      pick(object_id, removeWithMirror(balls, picked));
      changed = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Remove the picked ball (Delete); its children hang from its parent instead");
   ImGui::TextDisabled("%d of %d balls. Pick a ball in the list or in the viewport.", static_cast<int>(balls.size()), max_skeleton_balls);
   ImGui::PopID();
   return changed;
}

void addEditBallsTool(EditorExtensions& extensions)
{
   auto tool = std::make_shared<EditBallsTool>();
   ViewportToolExtension extension;
   extension.id = edit_balls_tool_id;
   extension.name = "Edit balls";
   extension.icon = ICON_FA_CIRCLE_NODES;
   extension.tooltip = "Grow, move and size the balls of a Skeleton shape";
   // The Properties panel of a skeleton starts it; a toolbar button would do nothing for other shapes.
   extension.started_by_panel = true;
   extension.owns_delete_key = true;
   extension.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   extension.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   extension.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(extension));
}
}  // namespace skeletonediting
