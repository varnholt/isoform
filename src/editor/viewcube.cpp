#include "editor/viewcube.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <vector>

#include "editor/editoricons.h"
#include "editor/guidemarks.h"
#include "editor/orbitcamera.h"
#include "editor/theme.h"
#include "editor/viewportoverlay.h"

namespace
{
constexpr float orbit_degrees_per_pixel = 0.4f;
constexpr float view_cube_size = 96.0f;
constexpr float view_cube_half = 0.3f;  // half the cube edge as a share of its square, so corners stay inside when turned
constexpr float view_cube_face_alpha = 0.85f;
constexpr float aligned_dot = 0.999f;
constexpr int cube_faces = 6;
constexpr float view_cube_label_facing = 0.5f;
constexpr float view_cube_highlight = 2.0f;
constexpr float overlay_margin = 8.0f;
constexpr float pan_handle_size = 32.0f;
constexpr float pan_handle_gap = 4.0f;
constexpr float pan_handle_alpha = 0.85f;

// The six faces of the view cube, Z up: the normal points from the cube toward the eye of that view.
struct CubeFace
{
   glm::vec3 normal;
   const char* label;
};
constexpr CubeFace cube_face_list[cube_faces] = {
   {{0, 0, 1}, "Top"},
   {{0, 0, -1}, "Bottom"},
   {{0, -1, 0}, "Front"},
   {{0, 1, 0}, "Back"},
   {{-1, 0, 0}, "Left"},
   {{1, 0, 0}, "Right"},
};

void faceView(OrbitCamera& camera, const glm::vec3& normal)
{
   // The named views keep their names in the corner; the other faces give an aligned user view.
   for (const ViewPreset preset : {ViewPreset::Top, ViewPreset::Bottom, ViewPreset::Front, ViewPreset::Left})
   {
      OrbitCamera probe = camera;
      probe.setPreset(preset);
      if (glm::dot(glm::normalize(probe.eye() - probe.target), normal) > aligned_dot)
      {
         camera.setPreset(preset);
         return;
      }
   }
   camera.setPreset(ViewPreset::Front);
   camera.yaw_degrees = glm::degrees(std::atan2(normal.y, normal.x));
   camera.preset = ViewPreset::User;
}

// Panning otherwise needs the middle mouse button, which a laptop touchpad does not have.
void drawPanHandle(OrbitCamera& camera, const glm::vec2& size, const ImVec2& cube_corner, float cube, bool& dragged)
{
   const float handle = theme::px(pan_handle_size);
   const ImVec2 corner{cube_corner.x + (cube - handle) * 0.5f, cube_corner.y + cube + theme::px(pan_handle_gap)};
   ImGui::SetCursorScreenPos(corner);
   ImGui::InvisibleButton("##pan_handle", {handle, handle});
   const bool hovered = ImGui::IsItemHovered();
   const bool active = ImGui::IsItemActive();
   if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
   {
      const ImVec2 delta = ImGui::GetIO().MouseDelta;
      camera.pan({delta.x, delta.y}, size.y);
      dragged = true;
   }
   if (ImGui::IsItemDeactivated())
   {
      dragged = false;
   }

   const ImVec2 center{corner.x + handle * 0.5f, corner.y + handle * 0.5f};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddCircleFilled(center, handle * 0.5f, theme::color(theme::colors().raised_background, pan_handle_alpha));
   draw->AddCircle(
      center,
      handle * 0.5f,
      theme::color((hovered || active) ? theme::colors().accent : theme::colors().text_faint),
      0,
      (hovered || active) ? theme::px(view_cube_highlight) : 1.0f
   );
   const ImVec2 icon_size = ImGui::CalcTextSize(editoricons::pan_view);
   draw->AddText({center.x - icon_size.x * 0.5f, center.y - icon_size.y * 0.5f}, theme::color(theme::colors().text), editoricons::pan_view);
   if (hovered && !active)
   {
      ImGui::SetTooltip("Pan: drag to move the view (also middle drag, Shift+left drag or two-finger scroll)");
   }
}
}  // namespace

void viewcube::draw(OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size, bool& dragged)
{
   const float cube = theme::px(view_cube_size);
   const ImVec2 corner{origin.x + size.x - cube - theme::px(overlay_margin), origin.y + theme::px(overlay_margin)};
   const glm::vec2 center{corner.x + cube * 0.5f, corner.y + cube * 0.5f};
   const glm::vec3 right = camera.right();
   const glm::vec3 up = camera.up();
   const glm::vec3 toward_eye = -camera.forward();
   const float half = cube * view_cube_half;
   auto project = [&](const glm::vec3& p) { return ImVec2{center.x + glm::dot(p, right) * half, center.y - glm::dot(p, up) * half}; };

   ImGui::SetCursorScreenPos(corner);
   ImGui::InvisibleButton("##view_cube", {cube, cube});
   guidemarks::item("view:cube");
   const bool hovered = ImGui::IsItemHovered();
   if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
   {
      const ImVec2 delta = ImGui::GetIO().MouseDelta;
      camera.orbit(camera.target, -delta.x * orbit_degrees_per_pixel, delta.y * orbit_degrees_per_pixel);
      dragged = true;
   }

   // Faces toward the eye, far ones first, so the nearest face ends up on top and gets the click.
   std::vector<int> visible;
   for (int face = 0; face < cube_faces; ++face)
   {
      if (glm::dot(cube_face_list[face].normal, toward_eye) > 0.0f)
      {
         visible.push_back(face);
      }
   }
   std::ranges::sort(
      visible, [&](int a, int b) { return glm::dot(cube_face_list[a].normal, toward_eye) < glm::dot(cube_face_list[b].normal, toward_eye); }
   );
   const ImVec2 mouse = ImGui::GetIO().MousePos;
   int hovered_face = -1;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   for (const int face : visible)
   {
      const glm::vec3 n = cube_face_list[face].normal;
      const glm::vec3 a = (std::abs(n.z) > 0.0f) ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
      const glm::vec3 b = glm::cross(n, a);
      const ImVec2 quad[4] = {project(n + a + b), project(n + a - b), project(n - a - b), project(n - a + b)};
      ImVec2 quad_min = quad[0];
      ImVec2 quad_max = quad[0];
      for (const ImVec2& point : quad)
      {
         quad_min = {std::min(quad_min.x, point.x), std::min(quad_min.y, point.y)};
         quad_max = {std::max(quad_max.x, point.x), std::max(quad_max.y, point.y)};
      }
      if (hovered && (mouse.x >= quad_min.x) && (mouse.x <= quad_max.x) && (mouse.y >= quad_min.y) && (mouse.y <= quad_max.y))
      {
         hovered_face = face;
      }
      draw->AddConvexPolyFilled(quad, 4, theme::color(theme::colors().raised_background, view_cube_face_alpha));
      draw->AddPolyline(quad, 4, theme::color(theme::colors().text_faint), ImDrawFlags_Closed, 1.0f);
      const ImVec2 label_center = project(n);
      const ImVec2 text_size = ImGui::CalcTextSize(cube_face_list[face].label);
      // Labels only on faces turned enough toward the eye to be readable.
      if (glm::dot(n, toward_eye) > view_cube_label_facing)
      {
         draw->AddText(
            {label_center.x - text_size.x * 0.5f, label_center.y - text_size.y * 0.5f},
            theme::color(theme::colors().text),
            cube_face_list[face].label
         );
      }
   }
   if (hovered_face >= 0)
   {
      const glm::vec3 n = cube_face_list[hovered_face].normal;
      const glm::vec3 a = (std::abs(n.z) > 0.0f) ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
      const glm::vec3 b = glm::cross(n, a);
      const ImVec2 quad[4] = {project(n + a + b), project(n + a - b), project(n - a - b), project(n - a + b)};
      draw->AddPolyline(quad, 4, theme::color(theme::colors().accent), ImDrawFlags_Closed, theme::px(view_cube_highlight));
   }
   if (ImGui::IsItemDeactivated())
   {
      if (!dragged && (hovered_face >= 0))
      {
         faceView(camera, cube_face_list[hovered_face].normal);
      }
      dragged = false;
   }
   if (hovered)
   {
      ImGui::SetTooltip("View cube: click a face to look at it, drag to orbit");
   }
   drawPanHandle(camera, size, corner, cube, dragged);
}
