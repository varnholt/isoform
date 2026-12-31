#include "editor/viewportpanel.h"
#include "gpu/frametimings.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <limits>
#include <tuple>
#include <utility>

#include "core/shadergenerator.h"
#include "core/surfacecheck.h"
#include "editor/buildoverlay.h"
#include "editor/cameraguidespanel.h"
#include "editor/costlegend.h"
#include "editor/createpanel.h"
#include "editor/editorextensions.h"
#include "editor/editoricons.h"
#include "editor/lighticons.h"
#include "editor/mainmenu.h"
#include "editor/materialspanel.h"
#include "editor/modelingtools.h"
#include "editor/printcheckpanel.h"
#include "editor/scenecommands.h"
#include "editor/startuptimes.h"
#include "editor/surfacechecklegend.h"
#include "editor/surfacemapediting.h"
#include "editor/theme.h"
#include "editor/viewcube.h"
#include "editor/viewportoverlay.h"
#include "editor/widgets.h"
#include "gpu/programbinarycache.h"
#include "gpu/rendercost.h"

namespace
{
constexpr float orbit_degrees_per_pixel = 0.4f;
constexpr float zoom_drag_speed = 0.01f;
constexpr float wheel_zoom_step = 0.85f;
constexpr float scroll_pan_pixels = 40.0f;  // one wheel notch, or a short two-finger swipe
constexpr float click_tolerance_pixels = 4.0f;
// the views other than the active one render at half resolution
constexpr float inactive_view_resolution = 0.5f;
// the scene's distances are stored this long after its last change, so edits in a row do not store each step
constexpr double bake_settle_seconds = 0.4;
// taking a finished viewport shader over should take a few ms; longer than this, the log says why the editor froze
constexpr double slow_shader_handover_seconds = 1.0;
constexpr float wheel_settle_seconds = 0.3f;
// the render cost heat map counts the work per part on every 4th pixel in x and y, once a second: reading the counts
// back waits for the graphics card, too long to do in every frame
constexpr int cost_sample_spacing = 4;
constexpr double cost_sample_seconds = 1.0;
constexpr auto shading_failure_warning =
   "The graphics driver shades this scene wrongly (magenta). The scene may be too large for its shader compiler.";
constexpr float overlay_margin = 8.0f;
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

/// \brief grows a box so the visible lights sit inside it: zoom extents shows them, as 3ds Max does.
Bounds withLights(const Scene& scene, Bounds box)
{
   for (const SceneObject* light : viewportoverlay::visibleLights(scene))
   {
      const glm::vec3 at(scene.worldMatrix(light->id)[3]);
      box.min = glm::min(box.min, at);
      box.max = glm::max(box.max, at);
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

void ViewportPanel::updateScene(EditorContext& context, bool gizmo_changed)
{
   // a time the timeline shows moves objects away from their measured boxes, just like the gizmo does
   const int revision = context.document.revision();
   gizmo_changed = gizmo_changed || ((revision == context.animated_revision) && (revision != _scene_revision));
   // New measurements let the shader skip more empty space, so they count as a change too.
   // Each new box changes the live parameters. Batch them so the expensive unculled
   // scene is not redrawn on every intermediate measurement of a large model.
   const bool bounds_ready = _bounds && _bounds->isComplete() && _waiting_for_bounds;
   const bool cost_view_changed = (context.settings.cost_display != _scene_shows_cost);
   const bool surface_check_changed = (context.settings.surface_check_display != _scene_shows_surface_check);
   if ((context.document.revision() != _scene_revision) || bounds_ready || cost_view_changed || surface_check_changed)
   {
      if (surface_check_changed)
      {
         // the checker's looks have nothing in common with the shaded ones, so none of them is worth keeping
         _scene_shows_surface_check = context.settings.surface_check_display;
         _kept_code = {};
      }
      if (cost_view_changed)
      {
         _scene_shows_cost = context.settings.cost_display;
         _part_costs.clear();
         _next_cost_sample = 0.0;
      }
      // After New or Open the last scene has nothing to do with the new one, so only the grid shows until it is built.
      const bool same_document = (context.document.generation() == _scene_generation);
      if (!same_document)
      {
         _frame_all = false;
         _zoom_pending.reset();
         if (_frame_model_of_next_scene)
         {
            _zoom_pending = PendingZoom{context.document.scene().root().id, Framing::Model};
            _frame_model_of_next_scene = false;
         }
         _model_box.reset();
         _kept_code = {};
         _keep_code = true;
         _measuring_opened_scene = true;
         _opened_at = ImGui::GetTime();
      }
      _scene_revision = context.document.revision();
      _scene_generation = context.document.generation();
      // The gizmo runs after this frame's measurements, so the moved objects' boxes are stale: leave them and their
      // groups' out until they are measured again, but keep skipping everything else. Without any boxes every pixel
      // computes every part, and a big model like the toy plane then runs past the time after which Windows resets
      // the graphics driver (#166).
      _waiting_for_bounds = _bounds && (gizmo_changed || !_bounds->isComplete());
      // An opened scene shows only the grid until every object is measured. Without boxes every pixel computes every
      // part, and one frame of a big model then runs past the time after which Windows resets the graphics driver.
      _measuring_opened_scene = _measuring_opened_scene && _bounds && !_bounds->isComplete();
      static const Scene nothing;
      const ObjectBoundsMap current =
         (_bounds && gizmo_changed) ? _bounds->currentBounds(context.document.scene(), context.library) : ObjectBoundsMap{};
      const auto* boxes = _bounds ? (gizmo_changed ? &current : &_bounds->objectBounds()) : nullptr;
      const Scene& shown = _measuring_opened_scene ? nothing : context.document.scene();
      const KeptCode* kept = _keep_code ? &_kept_code : nullptr;
      GeneratedScene generated = _scene_shows_surface_check
                                    ? generateSurfaceCheckCode(shown, context.library, boxes, GroupLayout::Editing, kept)
                                    : generateSceneCode(shown, context.library, ParameterBinding::Live, boxes, GroupLayout::Editing, kept);
      if (_keep_code)
      {
         _kept_code = std::move(generated.kept);
      }
      _generator_errors = joined(generated.errors);
      if (!generated.warnings.empty())
      {
         _generator_errors += (_generator_errors.empty() ? "" : "\n") + joined(generated.warnings);
      }
      // the stored distances belong to the last scene; they are made again once this one stops changing
      _renderer.clearBakedDistances();
      _bake_scene = generated;
      _bake_wanted = !_measuring_opened_scene;
      _bake_after = ImGui::GetTime() + bake_settle_seconds;
      _requested_model = !_measuring_opened_scene && !context.document.scene().root().children.empty();
      if (!same_document)
      {
         _showing_model = false;
      }
      if (!_renderer.requestScene(withCostCounters(generated), same_document))
      {
         _scene_error = _renderer.compileError();
      }
#ifdef __EMSCRIPTEN__
      // Browsers on Direct3D take many seconds to link the editing program once a scene has groups in groups (#214).
      // Until it is ready, a draft with every group written out (no member tables, no loops in loops) shows the scene.
      else if (_requested_model && _renderer.sceneBuildProgress().building)
      {
         GeneratedScene draft =
            generateSceneCode(context.document.scene(), context.library, ParameterBinding::Live, boxes, GroupLayout::Unrolled);
         // a draft longer than the editing program would not link sooner, and would hold it up
         if (draft.errors.empty() && (draft.code.size() < generated.code.size()))
         {
            _renderer.requestDraft(withCostCounters(draft));
         }
      }
#endif
      else if (!_renderer.sceneBuildProgress().building)
      {
         _scene_error = _generator_errors;
      }
   }

   const auto poll_start = std::chrono::steady_clock::now();
   if (const auto built = _renderer.pollScene())
   {
      // NVIDIA reports a program complete and still finishes it in the first call that asks for its link status;
      // nothing in the editor's process can do that work off the frame
      if (const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - poll_start).count();
          waited > slow_shader_handover_seconds)
      {
         char note[160];
         std::snprintf(
            note, sizeof(note), "The graphics driver needed %.1f s to finish the viewport shader; the editor waited for it.", waited
         );
         context.log.add(LogWindow::Level::Info, note);
      }
      if (*built)
      {
         _showing_model = _requested_model;
         _built_a_model = _built_a_model || _showing_model;
         _scene_error = _generator_errors;
      }
      else if (_keep_code)
      {
         // a kept function may no longer fit this scene: build the scene's own code before reporting anything
         _keep_code = false;
         _kept_code = {};
         _scene_revision = -1;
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

   // only once the objects are measured: before that the panel may not have its final size
   if (const auto shot = cameraAt(context.document.scene().animation.camera, 0.0f);
       _use_stored_camera && shot && _zoom_pending && _bounds && _bounds->isComplete())
   {
      _cameras[_view].lookThrough(*shot, _size.x / _size.y, shot->target);
      _zoom_pending.reset();
   }
   if (!gizmo_changed && _zoom_pending && (_bounds != nullptr))
   {
      const auto& scene = context.document.scene();
      const int id = _zoom_pending->id;
      const bool with_lights = (_zoom_pending->framing == Framing::ModelAndLights);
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
         frameBounds((whole && with_lights) ? withLights(scene, *known) : *known);
      }
      else
      {
         _frame_all = false;
         _cameras[_view].frame(whole ? glm::vec3(0.0f) : glm::vec3(scene.worldMatrix(id)[3]), default_frame_radius_mm);
      }
   }
}

float ViewportPanel::surfaceCheckSquare(const EditorContext& context) const
{
   if (context.settings.surface_check_mm > 0.0f)
   {
      return context.settings.surface_check_mm;
   }
   const std::optional<Bounds> scene_box = (_bounds != nullptr) ? _bounds->sceneBounds() : std::nullopt;
   return surfacecheck::squareSizeFor(scene_box.value_or(Bounds{glm::vec3(-default_frame_radius_mm), glm::vec3(default_frame_radius_mm)}));
}

GeneratedScene ViewportPanel::withCostCounters(GeneratedScene scene) const
{
   if (_scene_shows_cost)
   {
      scene.code = rendercost::costViewCode(scene.code);
   }
   return scene;
}

bool ViewportPanel::isBuildingShader() const
{
   return _visible && _renderer.sceneBuildProgress().building;
}

bool ViewportPanel::isRefining() const
{
   return _visible && _renderer.isRefining();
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
   _visible = ImGui::Begin(maximized ? "##viewport_maximized" : panel_names::viewport, nullptr, flags);
   ImGui::PopStyleVar();
   if (_visible)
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
                  _swallow_click = true;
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
               ImGui::GetWindowDrawList()->AddRect(
                  pos, {pos.x + cell.x, pos.y + cell.y}, theme::color(theme::colors().accent), 0, 0, theme::px(3)
               );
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
   settings.colors = theme::colors().viewport;
   settings.selected_object_id = context.document.primary();
   // the tint would hide the mask and paint of the object being sculpted; its outline still shows the selection
   settings.tint_selected = (context.active_tool != sculpt_tool_id);
   settings.hovered_object_id = _hovered_id;
   // Moving the camera redraws everything, so it renders at the resolution the GPU manages within a frame (see
   // NavigationResolution). Moving an object or dragging a value keeps full resolution: the picture is what the user
   // aligns by. A focused text field is not a drag.
   const bool navigating = ((_drag != Drag::None) && (_drag != Drag::Click)) || wheel_settling || _cube_dragged;
   const bool value_dragged = ImGui::IsAnyItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
   const bool dragging = navigating || ImGuizmo::IsUsing() || value_dragged;
   const int width = std::max(1, static_cast<int>(_size.x * _pixel_scale));
   const int height = std::max(1, static_cast<int>(_size.y * _pixel_scale));
   settings.draft = context.settings.draft_shading || (context.settings.draft_while_dragging && dragging);
   settings.resolution_scale = (navigating && (_view == _active)) ? _navigation_resolution.choose(width * height) : 1.0f;
   settings.over_several_frames = true;
   if (context.settings.matcap_display)
   {
      settings.matcap = context.settings.matcap;
      settings.matcap_tint = context.settings.matcap_tint;
   }
   settings.print_check = context.settings.print_checks;
   settings.print_min_wall_mm = context.settings.print_min_wall_mm;
   settings.print_overhang_degrees = context.settings.print_overhang_degrees;
   const std::optional<Bounds> scene_box = (_bounds != nullptr) ? _bounds->sceneBounds() : std::nullopt;
   settings.print_plate_z = scene_box ? scene_box->min.z : 0.0f;
   settings.surface_check_mm = surfaceCheckSquare(context);
   if (_view != _active)
   {
      settings.draft = true;
      settings.resolution_scale = inactive_view_resolution;
      settings.hovered_object_id = -1;
   }
   if (!ImGuizmo::IsUsing())
   {
      keepModelInReach();
   }
   // Apply input before rendering, but composite the handles above the new image.
   ImDrawList* draw = ImGui::GetWindowDrawList();
   ImDrawListSplitter layers;
   layers.Split(draw, 2);
   layers.SetCurrentChannel(draw, 1);
   const auto revision = context.document.revision();
   const bool gizmo_hovered = _view == _active && drawGizmo(context, _origin, _size);
   if (revision != context.document.revision())
   {
      updateScene(context, true);
   }
   layers.SetCurrentChannel(draw, 0);
   updateBakedDistances(context, dragging);
   const bool sample_part_costs = _scene_shows_cost && (_view == _active) && !dragging && (ImGui::GetTime() >= _next_cost_sample);
   if (sample_part_costs)
   {
      _renderer.resetCostPerPart(context.document.scene().nextId());
      settings.cost_sample_spacing = cost_sample_spacing;
   }
   {
      FrameTimer timer(FrameStage::Draw);
      _renderer.render(width, height, _cameras[_view].viewportCamera(_size.x / _size.y), settings, _view);
   }
   if (sample_part_costs)
   {
      // nothing is counted while the program with the counters still builds, or when the still image was finished
      if (auto parts = rendercost::partCosts(context.document.scene(), _renderer.readCostPerPart()); !parts.empty())
      {
         _part_costs = std::move(parts);
      }
      _next_cost_sample = ImGui::GetTime() + cost_sample_seconds;
   }
   // images drawn the way navigating draws them tell how sharp the next navigating frames can be
   while (const auto timing = _renderer.pollSceneTiming())
   {
      if (timing->draft == (context.settings.draft_shading || context.settings.draft_while_dragging))
      {
         _navigation_resolution.measured(timing->milliseconds, timing->pixels);
      }
   }

   // The frame's origin is at the bottom left, so the image is drawn upside down.
   draw->AddImage(
      static_cast<ImTextureID>(static_cast<std::intptr_t>(_renderer.colorTexture())),
      position,
      {position.x + _size.x, position.y + _size.y},
      {0, 1},
      {1, 0}
   );
   _references.draw(context.document.scene(), _cameras[_view], _origin, _size);
   layers.Merge(draw);

   if (_view != _active)
   {
      drawOverlay(context, _origin, _size);
      drawBringBack(context, _origin, _size);
      return;
   }
   acceptDrop(context);
   viewcube::draw(_cameras[_view], _origin, _size, _cube_dragged);
   if (_measuring_opened_scene && (_bounds != nullptr))
   {
      // a big scene takes a while; without a word the empty grid looks like a failed open (#168)
      const auto progress = _bounds->progress();
      buildoverlay::drawMeasuring(
         progress.measured, progress.total, static_cast<float>(ImGui::GetTime() - _opened_at), isFirstStart(), _origin, _size
      );
   }
   else
   {
      // one box at a time, and "the last version" only when the program in use shows a model (#217)
      auto progress = _renderer.sceneBuildProgress();
      if (_showing_model || (_requested_model && progress.showing_draft))
      {
         startuptimes::mark("model_picture");
      }
      if (_showing_model && !progress.building && !_renderer.isRefining())
      {
         startuptimes::mark("full_quality");
      }
      progress.showing_previous = progress.showing_previous && _showing_model;
      buildoverlay::draw(progress, isFirstStart(), _origin, _size);
   }
   drawOverlay(context, _origin, _size);
   drawBringBack(context, _origin, _size);
   handleMouse(context, _origin, _size, gizmo_hovered);
}

bool ViewportPanel::isFirstStart() const
{
   return !_built_a_model && programbinarycache::startedEmpty();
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

   // The click that made this view active only activates it, as in 3ds Max: it does not pick, clear the selection,
   // open the context menu or reach the active tool. Ignore mouse input until that click's buttons are released.
   if (_swallow_click)
   {
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
          !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
      {
         _swallow_click = false;
      }
      _hovered_id = -1;
      return;
   }

   if (inside)
   {
      context.hint = "Click: select (Ctrl adds) | Alt+Middle drag: orbit | Middle or Shift+left drag: pan | Wheel or Alt+Right drag: zoom";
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
         _drag_button = ImGuiMouseButton_Middle;
         _orbit_pivot = orbitPivot(context);
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && io.KeyShift && (tool == nullptr))
      {
         // a touchpad has no middle button
         _drag = Drag::Pan;
         _drag_button = ImGuiMouseButton_Left;
      }
      else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && io.KeyAlt)
      {
         _drag = Drag::Zoom;
         _drag_button = ImGuiMouseButton_Right;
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
      if ((io.MouseWheelH != 0.0f) || (io.KeyShift && (io.MouseWheel != 0.0f)))
      {
         // A two-finger swipe sideways scrolls horizontally; Shift turns the wheel into an up and down pan.
         const float vertical = io.KeyShift ? io.MouseWheel : 0.0f;
         _cameras[_view].pan(glm::vec2{io.MouseWheelH, vertical} * scroll_pan_pixels, size.y);
         _last_wheel_time = static_cast<float>(ImGui::GetTime());
      }
      else if (io.MouseWheel != 0.0f)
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
         _drag = ImGui::IsMouseDown(_drag_button) ? Drag::Orbit : Drag::None;
         break;
      case Drag::Pan:
         _cameras[_view].pan(delta, size.y);
         _drag = ImGui::IsMouseDown(_drag_button) ? Drag::Pan : Drag::None;
         break;
      case Drag::Zoom:
         _cameras[_view].zoom(std::exp(delta.y * zoom_drag_speed), {0.0f, 0.0f}, size.y);
         _drag = ImGui::IsMouseDown(_drag_button) ? Drag::Zoom : Drag::None;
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
   if (bool hovered = false; surfacemapediting::drawGizmo(context, camera, origin, size, hovered))
   {
      return hovered;
   }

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
      if ((type != nullptr) && (type->kind == NodeKind::Pattern))
      {
         modelingtools::applyPattern(context, *type, object_id, *point);
      }
      else if (type != nullptr)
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

void ViewportPanel::drawOverlay(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   const float margin = theme::px(overlay_margin);
   ImGui::SetCursorScreenPos({origin.x + margin, origin.y + margin});
   ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().overlay_button);
   const std::string label = std::string("[ ") + presetName(_cameras[_view].preset) + " ]";
   if (ImGui::Button(label.c_str()))
   {
      ImGui::OpenPopup("##view_menu");
   }
   ImGui::PopStyleColor();
   widgets::tooltip("Choose a view: P perspective, T top, B bottom, F front, L left");
   if (ImGui::BeginPopup("##view_menu"))
   {
      // the same items, words and icons as in the View menu
      for (const Command command : {Command::ViewPerspective, Command::ViewTop, Command::ViewBottom, Command::ViewFront, Command::ViewLeft})
      {
         commandMenuItem(context, command);
      }
      ImGui::Separator();
      commandMenuItem(context, Command::ZoomExtents);
      const std::string zoom_all = editoricons::label(commandInfo(Command::ZoomExtents).icon, "Zoom extents in all views");
      if ((context.settings.view_count > 1) && ImGui::MenuItem(zoom_all.c_str()))
      {
         _frame_all = true;
         context.commands.post(Command::ZoomExtents);
      }
      commandMenuItem(context, Command::ToggleGrid, context.settings.show_grid);
      commandMenuItem(context, Command::ToggleCameraGuides, context.settings.show_camera_guides);
      commandMenuItem(context, Command::ToggleDraftShading, context.settings.draft_shading);
      commandMenuItem(context, Command::ToggleDraftWhileDragging, context.settings.draft_while_dragging);
      commandMenuItem(context, Command::ToggleMatcap, context.settings.matcap_display);
      commandMenuItem(context, Command::ToggleCostView, context.settings.cost_display);
      commandMenuItem(context, Command::ToggleSurfaceCheck, context.settings.surface_check_display);
      commandMenuItem(context, Command::TogglePrintChecks, context.settings.print_checks);
      ImGui::EndPopup();
   }

   lighticons::draw(context, _cameras[_view], origin, size);
   if (_view == _active)
   {
      printcheckpanel::draw(context, origin, size);
      cameraguidespanel::draw(context, _cameras[_view], origin, size);
      costlegend::draw(context, _part_costs, origin, size);
      surfacechecklegend::draw(context, surfaceCheckSquare(context), origin, size);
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
      draw->AddRectFilled(banner_min, banner_max, theme::color(theme::colors().danger, error_banner_alpha));
      draw->AddText(
         {banner_min.x + margin, banner_min.y + ImGui::GetStyle().FramePadding.y}, theme::color(theme::colors().text_on_fill), text.c_str()
      );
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
   frameObject(context, context.document.scene().root().id, Framing::ModelAndLights);
}

void ViewportPanel::useStoredCamera()
{
   _use_stored_camera = true;
}

void ViewportPanel::frameModelOfNextScene()
{
   _frame_model_of_next_scene = true;
}

void ViewportPanel::zoomSelected(EditorContext& context)
{
   _frame_all = false;
   const int primary = context.document.primary();
   const bool has_selection = (context.document.scene().find(primary) != nullptr) && (primary != context.document.scene().root().id);
   frameObject(context, has_selection ? primary : context.document.scene().root().id, Framing::ModelAndLights);
}

void ViewportPanel::frameObject(EditorContext& context, int id, Framing framing)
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
         frameBounds((whole_scene && (framing == Framing::ModelAndLights)) ? withLights(scene, *known) : *known);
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
         _zoom_pending = PendingZoom{id, framing};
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
   // An opened scene first gets its own program: the stored distances need a large program of their own, and the
   // driver would build both at once. A failed build that is about to be retried (no scene revision) counts as building.
   const bool first_picture_pending = _requested_model && !_showing_model;
   if (!_bake_wanted || dragging || (ImGui::GetTime() < _bake_after) || _renderer.sceneBuildProgress().building || first_picture_pending ||
       (_scene_revision < 0) || _measuring_opened_scene || (_bounds == nullptr))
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
      frameObject(context, context.document.scene().root().id, Framing::Model);
   }
   widgets::tooltip("Frames the whole model again, keeping the view direction");
}
