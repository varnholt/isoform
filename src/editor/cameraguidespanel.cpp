#include "editor/cameraguidespanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/trigonometric.hpp>
#include <iterator>
#include <optional>
#include <vector>

#include "core/cameraguides.h"
#include "core/camerashot.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float margin = 8.0f;
constexpr float panel_width = 250.0f;
constexpr float line_width = 1.5f;
constexpr float rim_width = 3.5f;
constexpr ImU32 line_color = IM_COL32(255, 255, 255, 215);
constexpr ImU32 rim_color = IM_COL32(0, 0, 0, 110);
constexpr ImU32 outside_color = IM_COL32(0, 0, 0, 90);
constexpr float min_view_degrees = 5.0f;
constexpr float max_view_degrees = 120.0f;

// in reading order, as the corners lie in the picture
constexpr std::array<std::pair<PictureCorner, const char*>, picture_corner_count> corners{{
   {PictureCorner::UpperLeft, "Upper left"},
   {PictureCorner::UpperRight, "Upper right"},
   {PictureCorner::LowerLeft, "Lower left"},
   {PictureCorner::LowerRight, "Lower right"},
}};

/// the 16:9 picture inside the viewport
struct Frame
{
   glm::vec2 min;
   glm::vec2 size;
};

Frame largestFrame(const glm::vec2& origin, const glm::vec2& size)
{
   const glm::vec2 frame{std::min(size.x, size.y * shot_aspect), std::min(size.y, size.x / shot_aspect)};
   return {origin + 0.5f * (size - frame), frame};
}

std::optional<Bounds> selectedBounds(const EditorContext& context)
{
   const int id = context.document.primary();
   const bool selected = (context.document.scene().find(id) != nullptr) && (context.scene_bounds != nullptr);
   return selected ? context.scene_bounds->boundsOf(id) : std::nullopt;
}

glm::vec3 centerOf(const Bounds& box)
{
   return 0.5f * (box.min + box.max);
}

void drawStrokes(ImDrawList& draw, const Frame& frame, const std::vector<cameraguides::Stroke>& strokes)
{
   for (const auto& [color, width] : {std::pair{rim_color, rim_width}, std::pair{line_color, line_width}})
   {
      for (const cameraguides::Stroke& stroke : strokes)
      {
         std::vector<ImVec2> points;
         for (const glm::vec2& point : stroke)
         {
            const glm::vec2 at = frame.min + point * frame.size;
            points.emplace_back(at.x, at.y);
         }
         draw.AddPolyline(points.data(), static_cast<int>(points.size()), color, ImDrawFlags_None, theme::px(width));
      }
   }
}

// dims what lies outside the picture and draws the lines over it
void drawFrame(const EditorContext& context, const OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size)
{
   const CameraGuides& guides = context.settings.camera_guides;
   const Frame frame = largestFrame(origin, size);
   const glm::vec2 far_corner = frame.min + frame.size;
   ImDrawList& draw = *ImGui::GetWindowDrawList();
   if (frame.size.x < size.x)
   {
      draw.AddRectFilled({origin.x, origin.y}, {frame.min.x, origin.y + size.y}, outside_color);
      draw.AddRectFilled({far_corner.x, origin.y}, {origin.x + size.x, origin.y + size.y}, outside_color);
   }
   else
   {
      draw.AddRectFilled({origin.x, origin.y}, {origin.x + size.x, frame.min.y}, outside_color);
      draw.AddRectFilled({origin.x, far_corner.y}, {origin.x + size.x, origin.y + size.y}, outside_color);
   }

   std::vector<cameraguides::Stroke> strokes = cameraguides::compositionLines(guides);
   const ViewportCamera view = camera.viewportCamera(size.x / size.y);
   const glm::mat4 to_frame = glm::scale(glm::mat4(1.0f), glm::vec3(size / frame.size, 1.0f));
   const Bounds subject = selectedBounds(context).value_or(Bounds{camera.target, camera.target});
   const auto reference =
      cameraguides::sizeReferenceLines(guides.size_reference, {view.view, to_frame * view.projection, shot_aspect}, subject);
   strokes.insert(strokes.end(), reference.begin(), reference.end());
   draw.PushClipRect({frame.min.x, frame.min.y}, {far_corner.x, far_corner.y}, true);
   drawStrokes(draw, frame, strokes);
   draw.PopClipRect();
}

// four choices laid out like the corners of the picture
template <typename Item>
void cornerGrid(Item item)
{
   for (std::size_t i = 0; i < corners.size(); ++i)
   {
      if (i % 2 == 1)
      {
         ImGui::SameLine(0.5f * ImGui::GetContentRegionMax().x);
      }
      item(corners[i].first, corners[i].second);
   }
}

void linesSection(CameraGuides& guides)
{
   ImGui::Checkbox("Golden ratio", &guides.golden_ratio);
   widgets::tooltip("Lines at 38% and 62% of the picture: where they cross is a strong place for what matters most");
   ImGui::SameLine(0.5f * ImGui::GetContentRegionMax().x);
   ImGui::Checkbox("Thirds", &guides.thirds);
   ImGui::SeparatorText("Golden spiral into");
   ImGui::PushID("spiral");
   cornerGrid([&](PictureCorner corner, const char* name) { ImGui::Checkbox(name, &guides.spirals.at(static_cast<std::size_t>(corner))); });
   ImGui::PopID();
}

void sizeSection(CameraGuides& guides)
{
   constexpr std::array<const char*, 3> names{"None", "Ruler (1 m)", "Hand"};
   ImGui::SeparatorText("Size reference");
   int reference = static_cast<int>(guides.size_reference);
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
   if (ImGui::Combo("##size_reference", &reference, names.data(), static_cast<int>(names.size())))
   {
      guides.size_reference = static_cast<SizeReference>(reference);
   }
   widgets::tooltip(
      "Shows a 1 m ruler or an adult's hand beside the selected object, as large as it would look there.\n"
      "The ruler becomes 10 cm, 1 cm or 10 m long when that suits the picture better; its length stands on top."
   );
}

void placementSection(EditorContext& context, OrbitCamera& camera, float viewport_aspect)
{
   constexpr std::array<const char*, 3> horizons{"Horizon on the upper line", "Horizon on the lower line", "Horizon stays"};
   Settings& settings = context.settings;
   ImGui::SeparatorText("Place on golden ratio");
   ImGui::PushID("crossing");
   cornerGrid(
      [&](PictureCorner corner, const char* name)
      {
         if (ImGui::RadioButton(name, settings.placement_corner == corner))
         {
            settings.placement_corner = corner;
         }
      }
   );
   ImGui::PopID();
   int horizon = static_cast<int>(settings.placement_horizon);
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
   if (ImGui::Combo("##horizon", &horizon, horizons.data(), static_cast<int>(horizons.size())))
   {
      settings.placement_horizon = static_cast<HorizonLine>(horizon);
   }
   const std::optional<Bounds> selected = selectedBounds(context);
   ImGui::BeginDisabled(!selected);
   if (ImGui::Button(selected ? "Place selected object" : "Select an object to place", {ImGui::GetContentRegionAvail().x, 0.0f}))
   {
      const glm::vec3 center = centerOf(*selected);
      const ShotCamera placed = placeInPicture(
         camera.shotCamera(viewport_aspect),
         center,
         cameraguides::crossingAt(settings.placement_corner),
         cameraguides::horizonAt(settings.placement_horizon)
      );
      camera.lookThrough(placed, viewport_aspect, center);
      settings.camera_guides.golden_ratio = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Moves and turns only the camera, so the object's middle sits on the chosen crossing. No object moves.");
}

void pictureCameraSection(EditorContext& context, OrbitCamera& camera, float viewport_aspect)
{
   ImGui::SeparatorText("Picture camera");
   ShotCamera shot = camera.shotCamera(viewport_aspect);
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Angle of view");
   ImGui::SameLine(0.5f * ImGui::GetContentRegionMax().x);
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
   widgets::NumberSpec angle;
   angle.format = "%.0f\xc2\xb0";
   angle.speed = 0.2f;
   angle.step = 1.0f;
   angle.min_value = min_view_degrees;
   angle.max_value = max_view_degrees;
   if (widgets::numberValue("##angle_of_view", &shot.horizontal_degrees, 1, angle))
   {
      camera.lookThrough(shot, viewport_aspect, camera.target);
   }
   widgets::tooltip("Across the picture. 65 is a wide angle lens, 40 is what the eye sees, 20 a telephoto lens.");

   std::vector<CameraKey>& keys = context.document.scene().animation.camera;
   const bool moving = (keys.size() > 1);
   ImGui::BeginDisabled(moving);
   if (ImGui::Button("Use this view", {0.5f * ImGui::GetContentRegionAvail().x, 0.0f}))
   {
      if (!keys.empty())
      {
         shot.lens_radius_mm = keys.front().camera.lens_radius_mm;
         shot.focus_mm = keys.front().camera.focus_mm;
      }
      keys = {CameraKey{0.0f, shot}};
      context.document.touch();
   }
   ImGui::EndDisabled();
   widgets::tooltip(
      moving ? "The camera of this scene moves along its own keys, which stay as they are"
             : "Stores this view in the scene: path traced pictures (isoform_cli render) are then taken through it"
   );
   ImGui::SameLine();
   ImGui::BeginDisabled(keys.empty());
   if (ImGui::Button("Show it", {ImGui::GetContentRegionAvail().x, 0.0f}))
   {
      const auto model = (context.scene_bounds != nullptr) ? context.scene_bounds->sceneBounds() : std::nullopt;
      const ShotCamera& stored = keys.front().camera;
      camera.lookThrough(stored, viewport_aspect, model ? centerOf(*model) : stored.target);
   }
   ImGui::EndDisabled();
   widgets::tooltip(keys.empty() ? "This scene has no picture camera yet" : "Looks through the camera stored in the scene");
}
}  // namespace

namespace cameraguidespanel
{
void draw(EditorContext& context, OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size)
{
   Settings& settings = context.settings;
   if (!settings.show_camera_guides)
   {
      return;
   }
   drawFrame(context, camera, origin, size);

   const float gap = theme::px(margin);
   const float below_view_name = ImGui::GetFrameHeight() + 2.0f * gap;
   ImGui::SetNextWindowPos({origin.x + gap, origin.y + below_view_name});
   ImGui::SetNextWindowSize({theme::px(panel_width), 0.0f});
   ImGui::SetNextWindowBgAlpha(0.85f);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
   if (ImGui::Begin("##camera_guides", nullptr, flags))
   {
      if (ImGui::SmallButton(settings.camera_guides_unfolded ? ICON_FA_CHEVRON_UP : ICON_FA_CHEVRON_DOWN))
      {
         settings.camera_guides_unfolded = !settings.camera_guides_unfolded;
      }
      widgets::tooltip(settings.camera_guides_unfolded ? "Fold the panel up to see the whole picture" : "Show the settings");
      ImGui::SameLine();
      ImGui::TextUnformatted(ICON_FA_CAMERA "  Camera guides");
      ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
      if (ImGui::SmallButton(ICON_FA_XMARK))
      {
         settings.show_camera_guides = false;
      }
      widgets::tooltip("Turn the camera guides off (also View > Camera guides)");
      if (settings.camera_guides_unfolded)
      {
         // the fields' usual colour vanishes on the see-through panel
         ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered));
         ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
         const float viewport_aspect = size.x / size.y;
         linesSection(settings.camera_guides);
         sizeSection(settings.camera_guides);
         placementSection(context, camera, viewport_aspect);
         pictureCameraSection(context, camera, viewport_aspect);
         ImGui::PopStyleColor(2);
      }
   }
   ImGui::End();
}
}  // namespace cameraguidespanel
