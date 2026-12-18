#include "editor/viewportpanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "core/shadergenerator.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float orbit_degrees_per_pixel = 0.4f;
constexpr float zoom_drag_speed = 0.01f;
constexpr float wheel_zoom_step = 0.85f;
constexpr float click_tolerance_pixels = 4.0f;
// The view renders at half resolution while it moves, and for a moment after the last wheel step.
constexpr float navigating_resolution = 0.5f;
constexpr float wheel_settle_seconds = 0.3f;
constexpr float view_cube_size = 96.0f;
constexpr float overlay_margin = 8.0f;
constexpr ImVec4 overlay_button_color{0.0f, 0.0f, 0.0f, 0.35f};
constexpr float error_banner_alpha = 0.9f;
constexpr float min_frame_radius_mm = 5.0f;
constexpr float default_frame_radius_mm = 30.0f;

constexpr float nudge_mm = 1.0f;
constexpr float nudge_fast_mm = 10.0f;
constexpr float nudge_fine_mm = 0.1f;
constexpr float rotate_step_degrees = 15.0f;
constexpr float rotate_fast_degrees = 45.0f;
constexpr float rotate_fine_degrees = 1.0f;
constexpr float scale_step = 1.1f;
constexpr float scale_snap_step = 0.1f;

int keyAxis(ImGuiKey positive, ImGuiKey negative)
{
   return (ImGui::IsKeyPressed(positive, true) ? 1 : 0) - (ImGui::IsKeyPressed(negative, true) ? 1 : 0);
}

glm::mat4 rotateAround(const glm::vec3& point, const glm::vec3& axis, float degrees)
{
   return glm::translate(glm::mat4(1.0f), point) * glm::rotate(glm::mat4(1.0f), glm::radians(degrees), axis) *
          glm::translate(glm::mat4(1.0f), -point);
}

std::string joined(const std::vector<std::string>& lines)
{
   std::string text;
   for (const auto& line : lines)
   {
      text += (text.empty() ? "" : "\n") + line;
   }
   return text;
}
}  // namespace

bool ViewportPanel::initialize(std::string& error)
{
   return _renderer.initialize(error);
}

const OrbitCamera& ViewportPanel::camera() const
{
   return _camera;
}

const std::string& ViewportPanel::sceneError() const
{
   return _scene_error;
}

bool ViewportPanel::isInteracting() const
{
   return ((_drag != Drag::None) && (_drag != Drag::Click)) || ImGuizmo::IsUsing();
}

void ViewportPanel::setView(ViewPreset preset)
{
   _camera.setPreset(preset);
}

glm::ivec2 ViewportPanel::toPixels(const glm::vec2& point) const
{
   const glm::vec2 local = (point - _origin) * _pixel_scale;
   return {static_cast<int>(local.x), static_cast<int>(local.y)};
}

glm::vec3 ViewportPanel::focusPoint() const
{
   const glm::ivec2 center = toPixels(_origin + _size * 0.5f);
   return _renderer.pickPosition(center.x, center.y).value_or(_camera.target);
}

void ViewportPanel::updateScene(EditorContext& context)
{
   if (context.document.revision() == _scene_revision)
   {
      return;
   }
   _scene_revision = context.document.revision();
   const GeneratedScene generated = generateSceneCode(context.document.scene(), context.library, ParameterBinding::Live);
   if (!_renderer.setScene(generated))
   {
      _scene_error = _renderer.compileError();
      context.log.add(LogWindow::Level::Error, "Viewport shader: " + _scene_error);
      return;
   }
   _scene_error = joined(generated.errors);
}

void ViewportPanel::draw(EditorContext& context, bool maximized)
{
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove;
   if (maximized)
   {
      flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;
   }
   const bool visible = ImGui::Begin(maximized ? "##viewport_maximized" : panel_names::viewport, nullptr, flags);
   ImGui::PopStyleVar();
   if (visible)
   {
      drawContents(context);
   }
   ImGui::End();
}

void ViewportPanel::drawContents(EditorContext& context)
{
   updateScene(context);
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 position = ImGui::GetCursorScreenPos();
   const ImVec2 available = ImGui::GetContentRegionAvail();
   _origin = {position.x, position.y};
   _size = {std::max(available.x, 1.0f), std::max(available.y, 1.0f)};
   _pixel_scale = io.DisplayFramebufferScale.x;

   const bool wheel_settling = (_last_wheel_time >= 0.0f) && ((ImGui::GetTime() - _last_wheel_time) < wheel_settle_seconds);
   ViewportSettings settings;
   settings.show_grid = context.settings.show_grid;
   settings.grid_spacing_mm = context.settings.grid_spacing_mm;
   settings.selected_object_id = context.document.primary();
   settings.hovered_object_id = _hovered_id;
   settings.resolution_scale = (isInteracting() || wheel_settling || ImGui::IsAnyItemActive()) ? navigating_resolution : 1.0f;
   const int width = std::max(1, static_cast<int>(_size.x * _pixel_scale));
   const int height = std::max(1, static_cast<int>(_size.y * _pixel_scale));
   _renderer.render(width, height, _camera.viewportCamera(_size.x / _size.y), settings);

   ImDrawList* draw = ImGui::GetWindowDrawList();
   // The frame's origin is at the bottom left, so the image is drawn upside down.
   draw->AddImage(
      static_cast<ImTextureID>(static_cast<std::intptr_t>(_renderer.colorTexture())),
      position,
      {position.x + _size.x, position.y + _size.y},
      {0, 1},
      {1, 0}
   );

   const bool gizmo_hovered = drawGizmo(context, _origin, _size);
   drawViewCube(_origin, _size);
   drawOverlay(context, _origin, _size);
   handleMouse(context, _origin, _size, gizmo_hovered);
}

glm::vec3 ViewportPanel::orbitPivot(const EditorContext& context) const
{
   const int primary = context.document.primary();
   if (context.document.scene().find(primary) != nullptr)
   {
      return glm::vec3(context.document.scene().worldMatrix(primary)[3]);
   }
   return _camera.target;
}

void ViewportPanel::handleMouse(EditorContext& context, const glm::vec2& origin, const glm::vec2& size, bool gizmo_hovered)
{
   const ImGuiIO& io = ImGui::GetIO();
   const glm::vec2 mouse{io.MousePos.x, io.MousePos.y};
   const glm::vec2 delta{io.MouseDelta.x, io.MouseDelta.y};
   const bool inside = ImGui::IsWindowHovered() && (mouse.x >= origin.x) && (mouse.y >= origin.y) && (mouse.x < origin.x + size.x) &&
                       (mouse.y < origin.y + size.y);
   const bool blocked = gizmo_hovered || ImGui::IsAnyItemHovered() || ImGuizmo::IsUsing() || ImGuizmo::IsViewManipulateHovered() ||
                        ImGuizmo::IsUsingViewManipulate();

   if (inside)
   {
      context.hint = "Click: select (Ctrl adds) | Alt+Middle drag: orbit | Middle drag: pan | Wheel or Alt+Right drag: zoom";
   }

   if ((_drag == Drag::None) && inside && !blocked)
   {
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
      {
         _drag = io.KeyAlt ? Drag::Orbit : Drag::Pan;
         _orbit_pivot = orbitPivot(context);
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && io.KeyAlt)
      {
         _drag = Drag::Zoom;
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
      {
         ImGui::OpenPopup("##viewport_menu");
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
         _drag = Drag::Click;
         _drag_start = mouse;
      }
      if (io.MouseWheel != 0.0f)
      {
         const glm::vec2 from_center = mouse - (origin + size * 0.5f);
         _camera.zoom(std::pow(wheel_zoom_step, io.MouseWheel), from_center, size.y);
         _last_wheel_time = static_cast<float>(ImGui::GetTime());
      }
   }

   switch (_drag)
   {
      case Drag::Orbit:
         _camera.orbit(_orbit_pivot, -delta.x * orbit_degrees_per_pixel, delta.y * orbit_degrees_per_pixel);
         _drag = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? Drag::Orbit : Drag::None;
         break;
      case Drag::Pan:
         _camera.pan(delta, size.y);
         _drag = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? Drag::Pan : Drag::None;
         break;
      case Drag::Zoom:
         _camera.zoom(std::exp(delta.y * zoom_drag_speed), {0.0f, 0.0f}, size.y);
         _drag = ImGui::IsMouseDown(ImGuiMouseButton_Right) ? Drag::Zoom : Drag::None;
         break;
      case Drag::Click:
         if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
         {
            _drag = Drag::None;
            if (glm::length(mouse - _drag_start) <= click_tolerance_pixels)
            {
               const glm::ivec2 pixel = toPixels(mouse);
               const int id = _renderer.pickObject(pixel.x, pixel.y);
               if (io.KeyCtrl)
               {
                  context.document.toggleSelected(id);
               }
               else
               {
                  context.document.select((id > 0) ? id : -1);
               }
            }
         }
         break;
      case Drag::None:
         break;
   }

   if (inside && (_drag == Drag::None) && !blocked)
   {
      const glm::ivec2 pixel = toPixels(mouse);
      _hovered_id = _renderer.pickObject(pixel.x, pixel.y);
   }
   else if (!inside)
   {
      _hovered_id = -1;
   }

   if (ImGui::BeginPopup("##viewport_menu"))
   {
      for (const Command command : {Command::Group, Command::Ungroup, Command::Duplicate, Command::Delete})
      {
         const CommandInfo& info = commandInfo(command);
         if (ImGui::MenuItem(info.label, info.shortcut, false, !context.document.selection().empty()))
         {
            context.commands.post(command);
         }
      }
      ImGui::Separator();
      for (const Command command :
           {Command::ZoomExtents, Command::ViewPerspective, Command::ViewTop, Command::ViewFront, Command::ViewLeft})
      {
         const CommandInfo& info = commandInfo(command);
         if (ImGui::MenuItem(info.label, info.shortcut))
         {
            context.commands.post(command);
         }
      }
      ImGui::EndPopup();
   }
}

bool ViewportPanel::drawGizmo(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   Scene& scene = context.document.scene();
   const int primary = context.document.primary();
   if ((context.tool == Tool::Select) || (scene.find(primary) == nullptr))
   {
      return false;
   }
   const ViewportCamera camera = _camera.viewportCamera(size.x / size.y);
   ImGuizmo::SetOrthographic(camera.orthographic);
   ImGuizmo::SetDrawlist();
   ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);

   ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
   float snap[3] = {context.settings.grid_snap_mm, context.settings.grid_snap_mm, context.settings.grid_snap_mm};
   if (context.tool == Tool::Rotate)
   {
      operation = ImGuizmo::ROTATE;
      snap[0] = context.settings.angle_snap_degrees;
   }
   else if (context.tool == Tool::Scale)
   {
      operation = ImGuizmo::SCALE;
      snap[0] = scale_snap_step;
   }
   // Scaling always happens along the object's own axes; world-aligned scaling would shear a rotated object.
   const bool local = context.settings.gizmo_local || (context.tool == Tool::Scale);
   const bool snapping = (context.settings.snap_enabled != ImGui::GetIO().KeyCtrl);

   glm::mat4 world = scene.worldMatrix(primary);
   glm::mat4 delta(1.0f);
   if (ImGuizmo::Manipulate(
          glm::value_ptr(camera.view),
          glm::value_ptr(camera.projection),
          operation,
          local ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
          glm::value_ptr(world),
          glm::value_ptr(delta),
          snapping ? snap : nullptr
       ))
   {
      scenecommands::setWorldMatrix(scene, primary, world);
      if (context.tool == Tool::Move)
      {
         // Moving carries the rest of the selection along by the same offset.
         for (const int id : scenecommands::topLevelSelection(context.document))
         {
            if (id != primary)
            {
               scenecommands::setWorldMatrix(scene, id, delta * scene.worldMatrix(id));
            }
         }
      }
      context.document.touch();
   }
   if (ImGuizmo::IsOver() || ImGuizmo::IsUsing())
   {
      context.hint = "Drag an axis or plane | Ctrl while dragging toggles snapping";
   }
   return ImGuizmo::IsOver();
}

void ViewportPanel::drawViewCube(const glm::vec2& origin, const glm::vec2& size)
{
   const float cube = theme::px(view_cube_size);
   const ImVec2 position{origin.x + size.x - cube - theme::px(overlay_margin), origin.y + theme::px(overlay_margin)};
   glm::mat4 view = glm::lookAt(_camera.eye(), _camera.target, _camera.up());
   const glm::mat4 before = view;
   ImGuizmo::ViewManipulate(glm::value_ptr(view), _camera.distance, position, {cube, cube}, 0);
   if (view != before)
   {
      _camera.setFromView(view);
   }
}

void ViewportPanel::drawOverlay(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   const float margin = theme::px(overlay_margin);
   ImGui::SetCursorScreenPos({origin.x + margin, origin.y + margin});
   ImGui::PushStyleColor(ImGuiCol_Button, overlay_button_color);
   const std::string label = std::string("[ ") + presetName(_camera.preset) + " ]";
   if (ImGui::Button(label.c_str()))
   {
      ImGui::OpenPopup("##view_menu");
   }
   ImGui::PopStyleColor();
   widgets::tooltip("Choose a view: P perspective, T top, B bottom, F front, L left");
   if (ImGui::BeginPopup("##view_menu"))
   {
      for (const Command command : {Command::ViewPerspective, Command::ViewTop, Command::ViewBottom, Command::ViewFront, Command::ViewLeft})
      {
         const CommandInfo& info = commandInfo(command);
         if (ImGui::MenuItem(info.label, info.shortcut))
         {
            context.commands.post(command);
         }
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Show Grid", commandInfo(Command::ToggleGrid).shortcut, context.settings.show_grid))
      {
         context.commands.post(Command::ToggleGrid);
      }
      ImGui::EndPopup();
   }

   if (!_scene_error.empty())
   {
      // A banner across the top, so a broken node is noticed while the last good shader keeps drawing.
      ImDrawList* draw = ImGui::GetWindowDrawList();
      const std::string first_line = _scene_error.substr(0, _scene_error.find('\n'));
      const std::string text = std::string(ICON_FA_TRIANGLE_EXCLAMATION "  ") + first_line;
      const float banner_height = ImGui::GetFrameHeight();
      const ImVec2 banner_min{origin.x, origin.y + size.y - banner_height};
      const ImVec2 banner_max{origin.x + size.x, origin.y + size.y};
      draw->AddRectFilled(banner_min, banner_max, theme::color(theme::danger, error_banner_alpha));
      draw->AddText({banner_min.x + margin, banner_min.y + ImGui::GetStyle().FramePadding.y}, IM_COL32_WHITE, text.c_str());
      ImGui::SetCursorScreenPos(banner_min);
      ImGui::InvisibleButton("##error_banner", {size.x, banner_height});
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
      {
         ImGui::SetTooltip("%s\n\nThe view keeps showing the last scene that compiled.", _scene_error.c_str());
      }
   }
}

void ViewportPanel::handleNudgeKeys(EditorContext& context)
{
   const std::vector<int> ids = scenecommands::topLevelSelection(context.document);
   if (ids.empty())
   {
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   const int horizontal = keyAxis(ImGuiKey_RightArrow, ImGuiKey_LeftArrow);
   const int vertical = keyAxis(ImGuiKey_UpArrow, ImGuiKey_DownArrow);
   const int depth = keyAxis(ImGuiKey_PageUp, ImGuiKey_PageDown);
   if ((horizontal == 0) && (vertical == 0) && (depth == 0))
   {
      return;
   }
   Scene& scene = context.document.scene();
   const glm::vec3 right = _camera.right();
   const glm::vec3 up = _camera.up();
   const glm::vec3 forward = _camera.forward();
   for (const int id : ids)
   {
      SceneObject* object = scene.find(id);
      const glm::mat4 world = scene.worldMatrix(id);
      const glm::vec3 center(world[3]);
      switch (context.tool)
      {
         case Tool::Select:
         case Tool::Move:
         {
            const float step = io.KeyShift ? nudge_fast_mm : (io.KeyCtrl ? nudge_fine_mm : nudge_mm);
            const glm::vec3 offset =
               (right * static_cast<float>(horizontal) + up * static_cast<float>(vertical) + forward * static_cast<float>(depth)) * step;
            scenecommands::setWorldMatrix(scene, id, glm::translate(glm::mat4(1.0f), offset) * world);
            break;
         }
         case Tool::Rotate:
         {
            const float step = io.KeyShift ? rotate_fast_degrees : (io.KeyCtrl ? rotate_fine_degrees : rotate_step_degrees);
            // Right turns the front of the object to the right, Up tips it upward, Page Up rolls it.
            glm::mat4 turned = rotateAround(center, up, step * static_cast<float>(horizontal)) *
                               rotateAround(center, right, -step * static_cast<float>(vertical)) *
                               rotateAround(center, forward, step * static_cast<float>(depth)) * world;
            scenecommands::setWorldMatrix(scene, id, turned);
            break;
         }
         case Tool::Scale:
            object->transform.scale *= std::pow(scale_step, static_cast<float>(vertical));
            break;
      }
   }
   context.document.touch();
}

void ViewportPanel::zoomExtents(EditorContext& context, VolumeSampler& sampler)
{
   const Scene& scene = context.document.scene();
   const int primary = context.document.primary();
   const bool has_selection = (scene.find(primary) != nullptr);
   const Scene target = has_selection ? scenecommands::isolate(scene, primary) : scene;
   const GeneratedScene code = generateSceneCode(target, context.library, ParameterBinding::Baked);
   std::string error;
   const std::optional<Bounds> bounds = sampler.findBounds(code, scenecommands::searchBox(target), error);
   if (bounds.has_value())
   {
      const glm::vec3 center = (bounds->min + bounds->max) * 0.5f;
      _camera.frame(center, std::max(glm::length(bounds->max - bounds->min) * 0.5f, min_frame_radius_mm));
      return;
   }
   if (!error.empty())
   {
      context.log.add(LogWindow::Level::Error, "Zoom extents: " + error);
   }
   const glm::vec3 center = has_selection ? glm::vec3(scene.worldMatrix(primary)[3]) : glm::vec3(0.0f);
   _camera.frame(center, default_frame_radius_mm);
}
