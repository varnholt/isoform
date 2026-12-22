#include "editor/viewportpanel.h"
#include "gpu/frametimings.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <limits>
#include <tuple>
#include <utility>

#include "core/shadergenerator.h"
#include "editor/buildoverlay.h"
#include "editor/createpanel.h"
#include "editor/materialspanel.h"
#include "editor/modelingtools.h"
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
// the scene's distances are stored this long after its last change, so edits in a row do not store each step
constexpr double bake_settle_seconds = 0.4;
constexpr float wheel_settle_seconds = 0.3f;
constexpr auto shading_failure_warning =
   "The graphics driver shades this scene wrongly (magenta). The scene may be too large for its shader compiler.";
constexpr float view_cube_size = 96.0f;
constexpr float view_cube_half = 0.3f;  // half the cube edge as a share of its square, so corners stay inside when turned
constexpr float view_cube_face_alpha = 0.85f;
constexpr float aligned_dot = 0.999f;
constexpr int cube_faces = 6;
constexpr float view_cube_label_facing = 0.5f;
constexpr float view_cube_highlight = 2.0f;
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

std::string joined(const std::vector<std::string>& lines)
{
   std::string text;
   for (const auto& line : lines)
   {
      text += (text.empty() ? "" : "\n") + line;
   }
   return text;
}

/// \brief grows a box so the visible lights sit inside it: zoom extents shows them, as 3ds Max does.
Bounds withLights(const Scene& scene, Bounds box)
{
   std::vector<const SceneObject*> pending{&scene.root()};
   while (!pending.empty())
   {
      const SceneObject* object = pending.back();
      pending.pop_back();
      if (!object->visible)
      {
         continue;
      }
      if (object->kind == SceneObject::Kind::Light)
      {
         const glm::vec3 at(scene.worldMatrix(object->id)[3]);
         box.min = glm::min(box.min, at);
         box.max = glm::max(box.max, at);
         continue;
      }
      for (const auto& child : object->children)
      {
         pending.push_back(&child);
      }
   }
   return box;
}
}  // namespace

bool ViewportPanel::initialize(std::string& error)
{
   _cameras[1].setPreset(ViewPreset::Top);
   _cameras[2].setPreset(ViewPreset::Front);
   _cameras[3].setPreset(ViewPreset::Left);
   return _renderer.initialize(error, true);
}

const OrbitCamera& ViewportPanel::camera() const
{
   return _cameras[_view];
}

const std::string& ViewportPanel::sceneError() const
{
   return _scene_error;
}

bool ViewportPanel::isInteracting() const
{
   return ((_drag != Drag::None) && (_drag != Drag::Click)) || ImGuizmo::IsUsing();
}

void ViewportPanel::setBounds(const SceneBounds* bounds)
{
   _bounds = bounds;
}

void ViewportPanel::setScriptedMouse(std::vector<ScriptedMouse> steps)
{
   _script = std::move(steps);
   _script_step = 0;
}

void ViewportPanel::setView(ViewPreset preset)
{
   _cameras[_view].setPreset(preset);
}

glm::ivec2 ViewportPanel::toPixels(const glm::vec2& point) const
{
   const glm::vec2 local = (point - _origin) * _pixel_scale;
   return {static_cast<int>(local.x), static_cast<int>(local.y)};
}

glm::vec3 ViewportPanel::focusPoint() const
{
   const glm::ivec2 center = toPixels(_origin + _size * 0.5f);
   return _renderer.pickPosition(center.x, center.y).value_or(_cameras[_view].target);
}

void ViewportPanel::updateScene(EditorContext& context)
{
   // New measurements let the shader skip more empty space, so they count as a change too.
   // Each new box changes the live parameters. Batch them so the expensive unculled
   // scene is not redrawn on every intermediate measurement of a large model.
   const bool bounds_ready = _bounds && _bounds->isComplete() && _waiting_for_bounds;
   if ((context.document.revision() != _scene_revision) || bounds_ready)
   {
      // After New or Open the last scene has nothing to do with the new one, so only the grid shows until it is built.
      const bool same_document = (context.document.generation() == _scene_generation);
      if (!same_document)
      {
         _frame_all = false;
         _zoom_pending.reset();
         _model_box.reset();
         _measuring_opened_scene = true;
      }
      _scene_revision = context.document.revision();
      _scene_generation = context.document.generation();
      _waiting_for_bounds = _bounds && !_bounds->isComplete();
      // An opened scene shows only the grid until every object is measured. Without boxes every pixel computes every
      // part, and one frame of a big model then runs past the time after which Windows resets the graphics driver.
      _measuring_opened_scene = _measuring_opened_scene && _waiting_for_bounds;
      static const Scene nothing;
      const GeneratedScene generated = generateSceneCode(
         _measuring_opened_scene ? nothing : context.document.scene(),
         context.library,
         ParameterBinding::Live,
         (_bounds != nullptr) ? &_bounds->objectBounds() : nullptr
      );
      _generator_errors = joined(generated.errors);
      // the stored distances belong to the last scene; they are made again once this one stops changing
      _renderer.clearBakedDistances();
      _bake_scene = generated;
      _bake_wanted = !_measuring_opened_scene;
      _bake_after = ImGui::GetTime() + bake_settle_seconds;
      if (!_renderer.requestScene(generated, same_document))
      {
         _scene_error = _renderer.compileError();
      }
      else if (!_renderer.sceneBuildProgress().building)
      {
         _scene_error = _generator_errors;
      }
   }

   if (const auto built = _renderer.pollScene())
   {
      if (*built)
      {
         _scene_error = _generator_errors;
      }
      else
      {
         _scene_error = _renderer.compileError();
         context.log.add(LogWindow::Level::Error, "Viewport shader: " + _scene_error);
      }
   }

   // the count starts again with every new program, so a scene that draws right clears the warning
   if (const auto share = _renderer.pollShadingFailures(false))
   {
      const auto warning = (*share > broken_shading_share) ? std::string(shading_failure_warning) : std::string();
      if (!warning.empty() && (_shading_warning != warning))
      {
         context.log.add(LogWindow::Level::Error, "Viewport shader: " + warning);
      }
      _shading_warning = warning;
   }

   if (_zoom_pending && (_bounds != nullptr))
   {
      const auto& scene = context.document.scene();
      const int id = *_zoom_pending;
      const bool whole = id == scene.root().id;
      if (!whole && (context.document.primary() != id || !scene.find(id)))
      {
         _frame_all = false;
         _zoom_pending.reset();
         return;
      }
      const auto known = whole ? _bounds->sceneBounds() : _bounds->boundsOf(id);
      if (!known && !_bounds->isComplete())
      {
         return;
      }
      _zoom_pending.reset();
      if (known.has_value())
      {
         frameBounds(whole ? withLights(scene, *known) : *known);
      }
      else
      {
         _frame_all = false;
         _cameras[_view].frame(whole ? glm::vec3(0.0f) : glm::vec3(scene.worldMatrix(id)[3]), default_frame_radius_mm);
      }
   }
}

bool ViewportPanel::isBuildingShader() const
{
   return _renderer.sceneBuildProgress().building;
}

bool ViewportPanel::isRefining() const
{
   return _renderer.isRefining();
}

void ViewportPanel::draw(EditorContext& context, bool maximized)
{
   _references.controls(context, _cameras[_active], _size.x / _size.y);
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
      const int count = context.settings.view_count;
      if (_active >= count)
      {
         _active = 0;
      }
      _view = _active;
      updateScene(context);
      if (maximized || count == 1)
      {
         drawContents(context);
      }
      else
      {
         const ImVec2 start = ImGui::GetCursorScreenPos();
         const ImVec2 avail = ImGui::GetContentRegionAvail();
         const ImVec2 cell{std::max(1.0f, std::floor(avail.x / 2)), std::max(1.0f, std::floor(avail.y / (count / 2)))};
         const auto position = [&](int i) { return ImVec2(start.x + (i % 2) * cell.x, start.y + (i / 2) * cell.y); };
         if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !isInteracting() && !context.tool_busy &&
             (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)))
         {
            for (int i = 0; i < count; ++i)
            {
               const auto pos = position(i);
               if (ImGui::IsMouseHoveringRect(pos, {pos.x + cell.x, pos.y + cell.y}) && _active != i)
               {
                  _active = i;
                  _hovered_id = -1;
                  _frame_all = false;
                  _zoom_pending.reset();
                  break;
               }
            }
         }
         // Draw the active view last so picking and keyboard commands use its image and coordinates.
         for (int step = 1; step <= count; ++step)
         {
            _view = (_active + step) % count;
            const auto pos = position(_view);
            ImGui::SetCursorScreenPos(pos);
            ImGui::PushID(_view);
            ImGui::BeginChild("##tile", cell, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            drawContents(context);
            if (_view == _active)
            {
               ImGui::GetWindowDrawList()->AddRect(pos, {pos.x + cell.x, pos.y + cell.y}, theme::color(theme::accent), 0, 0, theme::px(3));
            }
            ImGui::EndChild();
            ImGui::PopID();
         }
      }
   }
   ImGui::End();
}

void ViewportPanel::drawContents(EditorContext& context)
{
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 position = ImGui::GetCursorScreenPos();
   const ImVec2 available = ImGui::GetContentRegionAvail();
   _origin = {position.x, position.y};
   _size = {std::max(available.x, 1.0f), std::max(available.y, 1.0f)};
   _pixel_scale = io.DisplayFramebufferScale.x;

   const bool wheel_settling = (_last_wheel_time >= 0.0f) && ((ImGui::GetTime() - _last_wheel_time) < wheel_settle_seconds);
   ViewportSettings settings;
   settings.wire = context.wire;
   settings.show_grid = context.settings.show_grid;
   settings.grid_spacing_mm = context.settings.grid_spacing_mm;
   settings.selected_object_id = context.document.primary();
   settings.hovered_object_id = _hovered_id;
   // Moving the camera redraws everything, so it renders at lower resolution. Moving an object or dragging a value
   // keeps full resolution: the picture is what the user aligns by. A focused text field is not a drag.
   const bool navigating = ((_drag != Drag::None) && (_drag != Drag::Click)) || wheel_settling;
   const bool value_dragged = ImGui::IsAnyItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
   const bool dragging = navigating || ImGuizmo::IsUsing() || value_dragged;
   settings.resolution_scale = navigating ? navigating_resolution : 1.0f;
   settings.draft = context.settings.draft_shading || (context.settings.draft_while_dragging && dragging);
   if (_view != _active)
   {
      settings.draft = true;
      settings.resolution_scale = navigating_resolution;
      settings.hovered_object_id = -1;
   }
   const int width = std::max(1, static_cast<int>(_size.x * _pixel_scale));
   const int height = std::max(1, static_cast<int>(_size.y * _pixel_scale));
   keepModelInReach();
   updateBakedDistances(context, dragging);
   {
      FrameTimer timer(FrameStage::Draw);
      _renderer.render(width, height, _cameras[_view].viewportCamera(_size.x / _size.y), settings, _view);
   }

   ImDrawList* draw = ImGui::GetWindowDrawList();
   // The frame's origin is at the bottom left, so the image is drawn upside down.
   draw->AddImage(
      static_cast<ImTextureID>(static_cast<std::intptr_t>(_renderer.colorTexture())),
      position,
      {position.x + _size.x, position.y + _size.y},
      {0, 1},
      {1, 0}
   );
   _references.draw(context.document.scene(), _cameras[_view], _origin, _size);

   if (_view != _active)
   {
      drawOverlay(context, _origin, _size);
      drawBringBack(context, _origin, _size);
      return;
   }
   acceptDrop(context);
   const bool gizmo_hovered = drawGizmo(context, _origin, _size);
   drawViewCube(_origin, _size);
   buildoverlay::draw(_renderer.sceneBuildProgress(), _origin, _size);
   drawOverlay(context, _origin, _size);
   drawBringBack(context, _origin, _size);
   handleMouse(context, _origin, _size, gizmo_hovered);
}

glm::vec3 ViewportPanel::orbitPivot(const EditorContext& context) const
{
   const int primary = context.document.primary();
   if (context.document.scene().find(primary) != nullptr)
   {
      return glm::vec3(context.document.scene().worldMatrix(primary)[3]);
   }
   // never empty space far away: the middle of the model
   return _model_box.has_value() ? (_model_box->min + _model_box->max) * 0.5f : _cameras[_view].target;
}

void ViewportPanel::handleMouse(EditorContext& context, const glm::vec2& origin, const glm::vec2& size, bool gizmo_hovered)
{
   const ImGuiIO& io = ImGui::GetIO();
   const glm::vec2 mouse{io.MousePos.x, io.MousePos.y};
   const glm::vec2 delta{io.MouseDelta.x, io.MouseDelta.y};
   const bool inside = ImGui::IsWindowHovered() && (mouse.x >= origin.x) && (mouse.y >= origin.y) && (mouse.x < origin.x + size.x) &&
                       (mouse.y < origin.y + size.y);
   const bool blocked = gizmo_hovered || ImGui::IsAnyItemHovered() || ImGuizmo::IsUsing();
   const ViewportToolExtension* tool =
      ((context.extensions != nullptr) && !context.active_tool.empty()) ? context.extensions->findTool(context.active_tool) : nullptr;

   if (inside)
   {
      context.hint = "Click: select (Ctrl adds) | Alt+Middle drag: orbit | Middle drag: pan | Wheel or Alt+Right drag: zoom";
   }
   if (tool != nullptr)
   {
      runTool(context, *tool, origin, size, inside && !blocked);
   }

   if ((_drag == Drag::None) && inside && !blocked)
   {
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Middle))
      {
         context.commands.post(Command::ZoomExtents);
      }
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
      {
         _drag = io.KeyAlt ? Drag::Orbit : Drag::Pan;
         _orbit_pivot = orbitPivot(context);
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && io.KeyAlt)
      {
         _drag = Drag::Zoom;
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && (tool == nullptr))
      {
         ImGui::OpenPopup("##viewport_menu");
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (tool == nullptr))
      {
         _drag = Drag::Click;
         _drag_start = mouse;
      }
      if (io.MouseWheel != 0.0f)
      {
         const glm::vec2 from_center = mouse - (origin + size * 0.5f);
         _cameras[_view].zoom(std::pow(wheel_zoom_step, io.MouseWheel), from_center, size.y);
         _last_wheel_time = static_cast<float>(ImGui::GetTime());
      }
   }

   switch (_drag)
   {
      case Drag::Orbit:
         _cameras[_view].orbit(_orbit_pivot, -delta.x * orbit_degrees_per_pixel, delta.y * orbit_degrees_per_pixel);
         _drag = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? Drag::Orbit : Drag::None;
         break;
      case Drag::Pan:
         _cameras[_view].pan(delta, size.y);
         _drag = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? Drag::Pan : Drag::None;
         break;
      case Drag::Zoom:
         _cameras[_view].zoom(std::exp(delta.y * zoom_drag_speed), {0.0f, 0.0f}, size.y);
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
      _hovered_id = _renderer.pollHover(pixel.x, pixel.y).value_or(_hovered_id);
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
           {Command::ZoomExtents, Command::ZoomSelected, Command::ViewPerspective, Command::ViewTop, Command::ViewFront, Command::ViewLeft})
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
   if ((context.tool == Tool::Select) || (scene.find(primary) == nullptr) || !context.active_tool.empty())
   {
      return false;
   }
   const ViewportCamera camera = _cameras[_view].viewportCamera(size.x / size.y);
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

   const std::vector<int> selected = scenecommands::topLevelSelection(context.document);
   const bool several = (selected.size() > 1);
   if (several && !ImGuizmo::IsUsing())
   {
      // Several objects turn and scale together around the middle of the selection, on world axes.
      _pivot = glm::translate(glm::mat4(1.0f), selectionCenter(context));
   }
   // The gizmo moves the selected object that holds the primary one: when a group and one of its members are
   // both selected, moving the member as well as the group would move it twice.
   int target = primary;
   for (int id = primary; id != 0;)
   {
      if (std::ranges::find(selected, id) != selected.end())
      {
         target = id;
         break;
      }
      const SceneObject* parent = scene.parentOf(id);
      id = (parent != nullptr) ? parent->id : 0;
   }
   glm::mat4 world = several ? _pivot : scene.worldMatrix(target);
   glm::mat4 delta(1.0f);
   if (ImGuizmo::Manipulate(
          glm::value_ptr(camera.view),
          glm::value_ptr(camera.projection),
          operation,
          (local && !several) ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
          glm::value_ptr(world),
          glm::value_ptr(delta),
          snapping ? snap : nullptr
       ))
   {
      if (several)
      {
         const glm::mat4 change = world * glm::inverse(_pivot);
         _pivot = world;
         for (const int id : selected)
         {
            scenecommands::setWorldMatrix(scene, id, change * scene.worldMatrix(id));
         }
         context.document.touch();
         return ImGuizmo::IsOver();
      }
      scenecommands::setWorldMatrix(scene, target, world);
      if (context.tool == Tool::Move)
      {
         // Moving carries the rest of the selection along by the same offset.
         for (const int id : selected)
         {
            if (id != target)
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

void ViewportPanel::runTool(
   EditorContext& context,
   const ViewportToolExtension& tool,
   const glm::vec2& origin,
   const glm::vec2& size,
   bool hovered
)
{
   const ImGuiIO& io = ImGui::GetIO();
   ViewportInput input;
   input.viewport_size = size;
   input.screen_origin = origin;
   input.mouse = glm::vec2{io.MousePos.x, io.MousePos.y} - origin;
   input.hovered = hovered;
   input.left_clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
   input.left_down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
   input.left_released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
   if (_script_step < _script.size())
   {
      const ScriptedMouse& step = _script[_script_step++];
      input.mouse = step.position * size;
      input.hovered = true;
      input.left_clicked = step.down && !_script_down;
      input.left_released = !step.down && _script_down;
      input.left_down = step.down;
      _script_down = step.down;
   }
   input.shift = io.KeyShift;
   input.ctrl = io.KeyCtrl;
   input.alt = io.KeyAlt;
   input.wheel = hovered ? io.MouseWheel : 0.0f;
   const ViewportCamera camera = _cameras[_view].viewportCamera(size.x / size.y);
   input.view_projection = camera.projection * camera.view;
   std::tie(input.ray_origin, input.ray_direction) = rayAt(origin + input.mouse);
   input.surface_at = [this, origin](glm::vec2 pixel)
   {
      const glm::ivec2 at = toPixels(origin + pixel);
      return _renderer.pickPosition(at.x, at.y);
   };
   input.object_at = [this, origin](glm::vec2 pixel)
   {
      const glm::ivec2 at = toPixels(origin + pixel);
      return _renderer.pickObject(at.x, at.y);
   };
   if (hovered && !tool.tooltip.empty())
   {
      context.hint = tool.name + ": " + tool.tooltip + " | Esc or right-click: stop";
   }
   if (tool.update && !tool.update(context, input))
   {
      context.active_tool.clear();
      return;
   }
   if (tool.draw_overlay)
   {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      draw->PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
      tool.draw_overlay(context, input, *draw);
      draw->PopClipRect();
   }
}

std::pair<glm::vec3, glm::vec3> ViewportPanel::rayAt(const glm::vec2& mouse) const
{
   const ViewportCamera camera = _cameras[_view].viewportCamera(_size.x / _size.y);
   const glm::vec2 local = mouse - _origin;
   const glm::vec2 ndc{local.x / _size.x * 2.0f - 1.0f, 1.0f - local.y / _size.y * 2.0f};
   const glm::mat4 inverse = glm::inverse(camera.projection * camera.view);
   const glm::vec4 near_point = inverse * glm::vec4(ndc, -1.0f, 1.0f);
   const glm::vec4 far_point = inverse * glm::vec4(ndc, 1.0f, 1.0f);
   const glm::vec3 origin = glm::vec3(near_point) / near_point.w;
   return {origin, glm::normalize(glm::vec3(far_point) / far_point.w - origin)};
}

void ViewportPanel::acceptDrop(EditorContext& context)
{
   const ImRect area{{_origin.x, _origin.y}, {_origin.x + _size.x, _origin.y + _size.y}};
   if (!ImGui::BeginDragDropTargetCustom(area, ImGui::GetID("##create_drop")))
   {
      return;
   }
   const glm::vec2 mouse{ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y};
   const glm::ivec2 pixel = toPixels(mouse);
   // A material goes onto the object under the mouse, which lights up while the material hovers over it.
   const int object_id = _renderer.pickObject(pixel.x, pixel.y);
   if (acceptMaterialDrop(context, object_id, false))
   {
      _hovered_id = object_id;
   }
   else if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(create_payload))
   {
      const NodeType* type = context.library.find(static_cast<const char*>(payload->Data));
      std::optional<glm::vec3> point = _renderer.pickPosition(pixel.x, pixel.y);
      if (!point.has_value())
      {
         // Off the model the shape lands on the floor; looking along the floor it goes to the focus point.
         const auto [origin, direction] = rayAt(mouse);
         const float t = (std::abs(direction.z) > 0.0f) ? (-origin.z / direction.z) : -1.0f;
         point = (t > 0.0f) ? (origin + direction * t) : focusPoint();
      }
      if (type != nullptr)
      {
         modelingtools::createObject(context, *type, context.create_mode, *point);
      }
   }
   ImGui::EndDragDropTarget();
}

glm::vec3 ViewportPanel::selectionCenter(const EditorContext& context) const
{
   const std::vector<int> ids = scenecommands::topLevelSelection(context.document);
   glm::vec3 sum(0.0f);
   for (const int id : ids)
   {
      const std::optional<Bounds> box = (_bounds != nullptr) ? _bounds->boundsOf(id) : std::nullopt;
      sum += box.has_value() ? (box->min + box->max) * 0.5f : glm::vec3(context.document.scene().worldMatrix(id)[3]);
   }
   return ids.empty() ? glm::vec3(0.0f) : sum / static_cast<float>(ids.size());
}

void ViewportPanel::faceView(const glm::vec3& normal)
{
   // The named views keep their names in the corner; the other faces give an aligned user view.
   for (const ViewPreset preset : {ViewPreset::Top, ViewPreset::Bottom, ViewPreset::Front, ViewPreset::Left})
   {
      OrbitCamera probe = _cameras[_view];
      probe.setPreset(preset);
      if (glm::dot(glm::normalize(probe.eye() - probe.target), normal) > aligned_dot)
      {
         _cameras[_view].setPreset(preset);
         return;
      }
   }
   _cameras[_view].setPreset(ViewPreset::Front);
   _cameras[_view].yaw_degrees = glm::degrees(std::atan2(normal.y, normal.x));
   _cameras[_view].preset = ViewPreset::User;
}

void ViewportPanel::drawViewCube(const glm::vec2& origin, const glm::vec2& size)
{
   const float cube = theme::px(view_cube_size);
   const ImVec2 corner{origin.x + size.x - cube - theme::px(overlay_margin), origin.y + theme::px(overlay_margin)};
   const glm::vec2 center{corner.x + cube * 0.5f, corner.y + cube * 0.5f};
   const glm::vec3 right = _cameras[_view].right();
   const glm::vec3 up = _cameras[_view].up();
   const glm::vec3 toward_eye = -_cameras[_view].forward();
   const float half = cube * view_cube_half;
   auto project = [&](const glm::vec3& p) { return ImVec2{center.x + glm::dot(p, right) * half, center.y - glm::dot(p, up) * half}; };

   ImGui::SetCursorScreenPos(corner);
   ImGui::InvisibleButton("##view_cube", {cube, cube});
   const bool hovered = ImGui::IsItemHovered();
   if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
   {
      const ImVec2 delta = ImGui::GetIO().MouseDelta;
      _cameras[_view].orbit(_cameras[_view].target, -delta.x * orbit_degrees_per_pixel, delta.y * orbit_degrees_per_pixel);
      _cube_dragged = true;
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
      draw->AddConvexPolyFilled(quad, 4, theme::color(theme::raised_background, view_cube_face_alpha));
      draw->AddPolyline(quad, 4, theme::color(theme::text_faint), ImDrawFlags_Closed, 1.0f);
      const ImVec2 label_center = project(n);
      const ImVec2 text_size = ImGui::CalcTextSize(cube_face_list[face].label);
      // Labels only on faces turned enough toward the eye to be readable.
      if (glm::dot(n, toward_eye) > view_cube_label_facing)
      {
         draw->AddText(
            {label_center.x - text_size.x * 0.5f, label_center.y - text_size.y * 0.5f},
            theme::color(theme::text),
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
      draw->AddPolyline(quad, 4, theme::color(theme::accent), ImDrawFlags_Closed, theme::px(view_cube_highlight));
   }
   if (ImGui::IsItemDeactivated())
   {
      if (!_cube_dragged && (hovered_face >= 0))
      {
         faceView(cube_face_list[hovered_face].normal);
      }
      _cube_dragged = false;
   }
   if (hovered)
   {
      ImGui::SetTooltip("View cube: click a face to look at it, drag to orbit");
   }
}

void ViewportPanel::drawOverlay(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   const float margin = theme::px(overlay_margin);
   ImGui::SetCursorScreenPos({origin.x + margin, origin.y + margin});
   ImGui::PushStyleColor(ImGuiCol_Button, overlay_button_color);
   const std::string label = std::string("[ ") + presetName(_cameras[_view].preset) + " ]";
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
      if (ImGui::MenuItem("Zoom Extents"))
      {
         context.commands.post(Command::ZoomExtents);
      }
      if (context.settings.view_count > 1 && ImGui::MenuItem("Zoom Extents in All Views"))
      {
         _frame_all = true;
         context.commands.post(Command::ZoomExtents);
      }
      if (ImGui::MenuItem("Show Grid", commandInfo(Command::ToggleGrid).shortcut, context.settings.show_grid))
      {
         context.commands.post(Command::ToggleGrid);
      }
      for (const auto& [command, checked] :
           {std::pair{Command::ToggleDraftShading, context.settings.draft_shading},
            std::pair{Command::ToggleDraftWhileDragging, context.settings.draft_while_dragging}})
      {
         const CommandInfo& info = commandInfo(command);
         if (ImGui::MenuItem(info.label, info.shortcut, checked))
         {
            context.commands.post(command);
         }
      }
      ImGui::EndPopup();
   }

   // Lights show as icons where they stand, with a line for the way they shine, as in 3ds Max. Clicking an
   // icon selects the light; W and E then move and aim it with the gizmo.
   {
      const Scene& scene = context.document.scene();
      const ViewportCamera camera = _cameras[_view].viewportCamera(size.x / size.y);
      const glm::mat4 to_clip = camera.projection * camera.view;
      ImDrawList* draw = ImGui::GetWindowDrawList();
      const float half_size = theme::px(24.0f);

      const auto project = [&](const glm::vec3& p, ImVec2& screen)
      {
         const glm::vec4 clip = to_clip * glm::vec4(p, 1.0f);
         if (clip.w <= 0.0f)
         {
            return false;
         }
         const glm::vec2 ndc = glm::vec2(clip) / clip.w;
         screen = ImVec2{origin.x + (ndc.x * 0.5f + 0.5f) * size.x, origin.y + (0.5f - ndc.y * 0.5f) * size.y};
         return (screen.x > origin.x - half_size) && (screen.x < origin.x + size.x + half_size) && (screen.y > origin.y - half_size) &&
                (screen.y < origin.y + size.y + half_size);
      };

      std::vector<const SceneObject*> lights;
      std::vector<const SceneObject*> pending{&scene.root()};
      while (!pending.empty())
      {
         const SceneObject* object = pending.back();
         pending.pop_back();
         if (!object->visible)
         {
            continue;
         }
         if (object->kind == SceneObject::Kind::Light)
         {
            lights.push_back(object);
            continue;
         }
         for (const auto& child : object->children)
         {
            pending.push_back(&child);
         }
      }

      for (const SceneObject* light : lights)
      {
         const glm::mat4 world = scene.worldMatrix(light->id);
         const glm::vec3 position(world[3]);
         ImVec2 at;
         if (!project(position, at))
         {
            continue;
         }
         const bool selected = context.document.isSelected(light->id);
         const ImU32 color = theme::color(selected ? theme::accent : theme::warning);
         const char* icon = (light->light.type == LightType::Directional) ? ICON_FA_SUN
                            : (light->light.type == LightType::Point)     ? ICON_FA_LIGHTBULB
                                                                          : ICON_FA_BULLSEYE;

         if (light->light.type != LightType::Point)
         {
            const glm::vec3 direction = glm::normalize(glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
            const float length = (light->light.type == LightType::Spot) ? std::min(light->light.range * 0.35f, 600.0f) : 400.0f;
            ImVec2 end;
            if (project(position + direction * length, end))
            {
               draw->AddLine(at, end, theme::color(theme::warning, 0.7f), theme::px(1.5f));
               draw->AddCircleFilled(end, theme::px(2.5f), color);
            }
            if (light->light.type == LightType::Spot)
            {
               // the cone edge, so the spot's spread shows while it is aimed
               const float spread = glm::radians(light->light.falloff_degrees);
               const glm::vec3 side = glm::normalize(glm::cross(direction, glm::vec3(0.0f, 0.0f, 1.0f)));
               const glm::vec3 other = glm::normalize(glm::cross(side, direction));
               for (const glm::vec3& around : {side, other, -side, -other})
               {
                  ImVec2 edge;
                  const glm::vec3 point = position + direction * length + around * std::tan(spread) * length;
                  if (project(point, edge))
                  {
                     draw->AddLine(at, edge, theme::color(theme::warning, 0.25f), theme::px(1.0f));
                  }
               }
            }
         }
         else
         {
            draw->AddCircle(at, theme::px(9.0f), theme::color(theme::warning, 0.35f), 0, theme::px(1.0f));
         }

         ImGui::SetCursorScreenPos({at.x - half_size * 0.5f, at.y - half_size * 0.5f});
         ImGui::PushID(light->id);
         ImGui::InvisibleButton("##light_icon", {half_size, half_size});
         const bool hovered = ImGui::IsItemHovered();
         if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
         {
            if (ImGui::GetIO().KeyCtrl)
            {
               context.document.toggleSelected(light->id);
            }
            else
            {
               context.document.select(light->id);
            }
         }
         if (hovered)
         {
            context.hint = "Light: click to select | W moves it, E aims it | change it in the Modify panel";
         }
         // the icon is larger than text size, so it reads at a glance
         ImFont* font = ImGui::GetFont();
         const float icon_size = ImGui::GetFontSize() * 1.7f;
         const ImVec2 text_size = font->CalcTextSizeA(icon_size, FLT_MAX, 0.0f, icon);
         draw->AddText(
            font, icon_size, {at.x - text_size.x * 0.5f, at.y - text_size.y * 0.5f}, hovered || selected ? IM_COL32_WHITE : color, icon
         );
         if (selected || hovered)
         {
            draw->AddText(
               {at.x + half_size * 0.6f, at.y - ImGui::GetTextLineHeight() * 0.5f}, theme::color(theme::text), light->name.c_str()
            );
         }
         ImGui::PopID();
      }
   }

   const auto& banner_message = _scene_error.empty() ? _shading_warning : _scene_error;
   if (!banner_message.empty())
   {
      // A banner across the top, so a broken node is noticed while the last good shader keeps drawing.
      ImDrawList* draw = ImGui::GetWindowDrawList();
      const std::string first_line = banner_message.substr(0, banner_message.find('\n'));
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
         if (_scene_error.empty())
         {
            ImGui::SetTooltip("%s", banner_message.c_str());
         }
         else
         {
            ImGui::SetTooltip("%s\n\nThe view keeps showing the last scene that compiled.", _scene_error.c_str());
         }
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
   const glm::vec3 right = _cameras[_view].right();
   const glm::vec3 up = _cameras[_view].up();
   const glm::vec3 forward = _cameras[_view].forward();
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

void ViewportPanel::zoomExtents(EditorContext& context)
{
   frameObject(context, context.document.scene().root().id);
}

void ViewportPanel::zoomSelected(EditorContext& context)
{
   _frame_all = false;
   const int primary = context.document.primary();
   const bool has_selection = (context.document.scene().find(primary) != nullptr) && (primary != context.document.scene().root().id);
   frameObject(context, has_selection ? primary : context.document.scene().root().id);
}

void ViewportPanel::frameObject(EditorContext& context, int id)
{
   _zoom_pending.reset();
   const Scene& scene = context.document.scene();
   const bool whole_scene = (id == scene.root().id);
   const SceneObject* target = scene.find(id);
   if ((target != nullptr) && (target->kind == SceneObject::Kind::Light))
   {
      // a light has no box to measure; frame the place where it stands
      _cameras[_view].frame(glm::vec3(scene.worldMatrix(id)[3]), default_frame_radius_mm);
      return;
   }
   if (_bounds != nullptr)
   {
      // Never start a synchronous measurement in response to a zoom command.
      const std::optional<Bounds> known = whole_scene ? _bounds->sceneBounds() : _bounds->boundsOf(id);
      if (known.has_value())
      {
         frameBounds(whole_scene ? withLights(scene, *known) : *known);
         return;
      }
      if (!_bounds->isComplete())
      {
         // Measuring a whole big scene here would hold the editor up; the boxes being measured anyway will do.
         // Until then the last known box frames it, so the model never drops out of sight meanwhile.
         if (whole_scene && !_frame_all && _model_box.has_value())
         {
            frameBounds(*_model_box);
         }
         _zoom_pending = id;
         return;
      }
   }
   _frame_all = false;
   const glm::vec3 center = whole_scene ? glm::vec3(0.0f) : glm::vec3(scene.worldMatrix(id)[3]);
   _cameras[_view].frame(center, default_frame_radius_mm);
}

void ViewportPanel::frameBounds(const Bounds& bounds)
{
   // a box that is empty or not a number would leave the camera nowhere
   const bool usable = glm::all(glm::lessThanEqual(bounds.min, bounds.max)) && std::isfinite(glm::length(bounds.max - bounds.min));
   if (!usable)
   {
      return;
   }
   const auto center = (bounds.min + bounds.max) * 0.5f;
   const float radius = std::max(glm::length(bounds.max - bounds.min) * 0.5f, min_frame_radius_mm);
   if (_frame_all)
   {
      for (auto& camera : _cameras)
      {
         camera.frame(center, radius);
      }
      _frame_all = false;
   }
   else
   {
      _cameras[_view].frame(center, radius);
   }
}

void ViewportPanel::updateBakedDistances(EditorContext& context, bool dragging)
{
   if (!context.settings.fast_rendering)
   {
      _renderer.clearBakedDistances();
      _bake_wanted = true;  // made again when Fast is chosen
      return;
   }
   if (!_bake_wanted || dragging || (ImGui::GetTime() < _bake_after) || _renderer.sceneBuildProgress().building ||
       _measuring_opened_scene || (_bounds == nullptr))
   {
      return;
   }
   const auto box = _bounds->sceneBounds();
   if (!box)
   {
      return;
   }
   std::string error;
   if (_renderer.bakeDistances(_bake_scene, *box, error, false))
   {
      _bake_wanted = false;
      const auto statistics = _renderer.bakeStatistics();
      if (statistics)
      {
         context.log.add(
            LogWindow::Level::Info,
            "Stored the scene's distances: " + std::to_string(statistics->bricks) + " bricks in " +
               std::to_string(static_cast<int>(statistics->seconds * 1000.0f)) + " ms"
         );
      }
   }
   else if (!error.empty())
   {
      _bake_wanted = false;
      context.log.add(LogWindow::Level::Error, "Cannot store the scene's distances: " + error);
   }
}

void ViewportPanel::keepModelInReach()
{
   const std::optional<Bounds> complete = (_bounds != nullptr) ? _bounds->sceneBounds() : std::nullopt;
   if (complete.has_value())
   {
      _model_box = complete;
   }
   if (!_model_box.has_value())
   {
      _cameras[_view].scene_reach_mm = 0.0f;
      return;
   }
   _cameras[_view].keepNear(*_model_box);
   if (!complete.has_value())
   {
      // objects are being measured again and may have moved out of the old box: the eye of an axis view goes far back
      _cameras[_view].scene_reach_mm = 0.0f;
   }
}

bool ViewportPanel::modelOutOfView() const
{
   if (!_model_box.has_value())
   {
      return false;
   }
   const ViewportCamera camera = _cameras[_view].viewportCamera(_size.x / _size.y);
   const glm::mat4 to_clip = camera.projection * camera.view;
   glm::vec2 lo(std::numeric_limits<float>::max());
   glm::vec2 hi(-std::numeric_limits<float>::max());
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec3 point(
         ((corner & 1) != 0) ? _model_box->max.x : _model_box->min.x,
         ((corner & 2) != 0) ? _model_box->max.y : _model_box->min.y,
         ((corner & 4) != 0) ? _model_box->max.z : _model_box->min.z
      );
      const glm::vec4 clip = to_clip * glm::vec4(point, 1.0f);
      if (clip.w <= 0.0f)
      {
         return false;  // a corner behind the eye: the box may still cross the view, so it does not count as lost
      }
      const glm::vec2 ndc = glm::vec2(clip) / clip.w;
      lo = glm::min(lo, ndc);
      hi = glm::max(hi, ndc);
   }
   return glm::any(glm::greaterThan(lo, glm::vec2(1.0f))) || glm::any(glm::lessThan(hi, glm::vec2(-1.0f)));
}

void ViewportPanel::drawBringBack(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   if (!modelOutOfView())
   {
      return;
   }
   const char* label = ICON_FA_EXPAND "  Model out of view - Bring back";
   const ImVec2 text = ImGui::CalcTextSize(label);
   const ImVec2 button{text.x + 2.0f * ImGui::GetStyle().FramePadding.x, ImGui::GetFrameHeight()};
   ImGui::SetCursorScreenPos({origin.x + 0.5f * (size.x - button.x), origin.y + 0.5f * (size.y - button.y)});
   if (ImGui::Button(label, button))
   {
      context.commands.post(Command::ZoomExtents);
   }
   widgets::tooltip("Frames the whole model again, keeping the view direction (Z)");
}
