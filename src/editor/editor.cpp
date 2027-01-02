#include "editor/editor.h"
#include "gpu/frametimings.h"
#include "gpu/programbinarycache.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>
#include <imgui_internal.h>

#include <algorithm>

#include "core/filepaths.h"
#include "core/nodeedit.h"
#include "core/scenejson.h"
#include "editor/browserfiles.h"
#include "editor/defaultscene.h"
#include "editor/filedialog.h"
#include "editor/modelingtools.h"
#include "editor/partplacing.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/timelinepanel.h"
#include "editor/widgets.h"

namespace
{
const char* const settings_file = "settings.json";
const char* const nodes_folder = "nodes";
// boxes of measured objects, so a scene opened again shows without measuring them first
const char* const measured_boxes_file = "measured_boxes.txt";
const char* const unsaved_popup = "Unsaved changes";
const char* const unsaved_creator_popup = "Unsaved changes in the Creator";
const char* const program_name = "Isoform";
const char* const untitled_name = "Untitled";

// Panel widths as shares of the window, kept within sizes in which their contents fit.
constexpr float left_share = 0.20f;
constexpr float right_share = 0.24f;
constexpr float create_share = 0.56f;
constexpr float bottom_height = 112.0f;  // the Timeline: its title and two rows of controls
// Time per frame for measuring object boxes: a few ms keep the view fluid, while the GPU and the driver do the work.
constexpr float bounds_budget_ms = 6.0f;
constexpr float left_width_min = 250.0f;
constexpr float left_width_max = 380.0f;
constexpr float right_width_min = 320.0f;
constexpr float right_width_max = 460.0f;
// A panel beside the viewport takes at most this share of the space it is split from, so the viewport stays usable
// at large interface sizes.
constexpr float max_panel_share = 0.35f;
// Ask the file system about the open scene twice a second: often enough for a person, cheap for the disk.
constexpr int watch_every_frames = 30;

std::optional<std::filesystem::file_time_type> lastWriteTime(const std::filesystem::path& path)
{
   std::error_code status;
   const auto time = std::filesystem::last_write_time(path, status);
   if (status)
   {
      return std::nullopt;
   }
   return time;
}

bool pressed(ImGuiKey key, bool ctrl = false, bool shift = false, bool alt = false)
{
   const ImGuiIO& io = ImGui::GetIO();
   return (io.KeyCtrl == ctrl) && (io.KeyShift == shift) && (io.KeyAlt == alt) && ImGui::IsKeyPressed(key, false);
}

/// \brief resizes the panels around the viewport by this factor, so they grow and shrink with the interface size
/// instead of keeping their pixel size while their text grows. The viewport takes the space that is left; panels
/// split from each other, like Create above Scene, keep their shares.
void scalePanelsAroundViewport(ImGuiDockNode* node, float factor)
{
   if ((node == nullptr) || !node->IsSplitNode())
   {
      return;
   }
   const int axis = node->SplitAxis;
   for (int side = 0; side < 2; ++side)
   {
      ImGuiDockNode* panel = node->ChildNodes[side];
      if (node->ChildNodes[1 - side]->HasCentralNodeChild)
      {
         panel->SizeRef[axis] = std::min(panel->Size[axis] * factor, std::max(panel->Size[axis], node->Size[axis] * max_panel_share));
      }
      scalePanelsAroundViewport(panel, factor);
   }
}
}  // namespace

Editor::Editor() : _context{_document, _library, _settings, _commands, _log}
{
   const std::filesystem::path settings_path = settingsFolder() / settings_file;
   const bool first_start = !std::filesystem::exists(settings_path);
   _settings.load(settings_path);
   _saved_appearance = _settings.appearance;

   for (const auto& message : _library.loadEmbedded())
   {
      _log.add(LogWindow::Level::Error, message);
   }
   const std::filesystem::path user_nodes = settingsFolder() / nodes_folder;
   for (const auto& message : _library.loadFolder(user_nodes))
   {
      _log.add(LogWindow::Level::Error, message);
   }
   _log.add(LogWindow::Level::Info, "User nodes are read from " + pathToUtf8(user_nodes));

#ifndef __EMSCRIPTEN__
   // the browser forgets its files on every reload, so it does not offer to save parts
   for (const auto& message : _user_parts.load(userparts::defaultFolder(), _library))
   {
      _log.add(LogWindow::Level::Error, message);
   }
   _context.user_parts = &_user_parts;
#endif

   _document.reset(first_start ? makeDefaultScene(_library) : Scene(), {});
   _context.focus_point = [this]() { return _viewport.focusPoint(); };
   _context.extensions = &_extensions;
   _context.pictures = &_pictures;
   _context.scene_bounds = &_scene_bounds;
   _context.sampler = &_sampler;
   registerModelingExtensions(_extensions);
   timelinepanel::addTimelinePanel(_extensions);
   registerAssetExtensions(_extensions);
   registerVoxelExtensions(_extensions);
   registerPluginExtensions(_extensions);
}

void Editor::initialize(GLFWwindow* window)
{
   _window = window;
   std::string error;
   // before the first program is built, so that every program can come from the cache
   programbinarycache::open(programbinarycache::userFolder());
   if (!_viewport.initialize(error))
   {
      _log.add(LogWindow::Level::Error, "Viewport: " + error);
   }
   else
   {
      _scene_bounds.enableBackgroundBuilds();
      _scene_bounds.keepBoxesIn(settingsFolder() / measured_boxes_file);
   }
   error.clear();
   if (!_sampler.initialize(error))
   {
      _log.add(LogWindow::Level::Error, "Volume sampler: " + error);
   }
   _viewport.setBounds(&_scene_bounds);
   updateTitle();
}

void Editor::generateRetopology()
{
   _context.show_retopology = true;
   _retopology.requestGenerate();
}

void Editor::useStoredCamera()
{
   _viewport.useStoredCamera();
}

void Editor::playTool(const std::string& tool_id, const std::string& create_type_id, std::vector<ScriptedMouse> steps)
{
   _context.active_tool = tool_id;
   _context.create_type_id = create_type_id;
   _viewport.setScriptedMouse(std::move(steps));
}

Settings& Editor::settings()
{
   return _settings;
}

void Editor::saveSettings()
{
   _settings.save(settingsFolder() / settings_file);
}

void Editor::saveAppearanceIfChanged()
{
   // saved right away: the browser page is never closed in an orderly way, so it would never save on quitting
   if (_settings.appearance != _saved_appearance)
   {
      _saved_appearance = _settings.appearance;
      saveSettings();
   }
}

const Document& Editor::document() const
{
   return _document;
}

bool Editor::shouldQuit() const
{
   return _quit;
}

bool Editor::isBusy() const
{
   return _context.animation_playing || (!_maximized && _creator.isBusy()) || _retopology.busy() || _print_dialog.busy() ||
          _stl_dialog.isBusy() || _viewport.isBuildingShader() || _pictures.isBusy() || _viewport.isRefining() ||
          !_scene_bounds.isComplete();
}

void Editor::post(Command command)
{
   _commands.post(command);
}

void Editor::select(int id)
{
   _document.select(id);
}

void Editor::requestQuit()
{
   if (_creator.hasUnsavedChanges())
   {
      _ask_about_creator = true;
      return;
   }
   runOrAskToSave(PendingAction::Quit);
}

void Editor::frame()
{
   _context.hint.clear();
   reloadSceneIfChanged();
   if (const auto recent = _menu.draw(_context, _maximized))
   {
      _pending_path = *recent;
      runOrAskToSave(PendingAction::OpenRecent);
   }
   saveAppearanceIfChanged();
   // Length and angle fields step by the snap sizes while snapping is on, like the gizmo.
   const Settings& settings = _context.settings;
   widgets::setStepSnap(settings.snap_enabled ? StepSnap{settings.grid_snap_mm, settings.angle_snap_degrees} : StepSnap{});
   _toolbar.draw(_context);
   drawDockspace();

   if (!_maximized)
   {
      if (!settings.left_collapsed)
      {
         _pictures.hold(_viewport.isBuildingShader());
         _create_panel.draw(_context);
         _library_panel.draw(_context);
         _materials_panel.draw(_context);
         _outliner.draw(_context);
      }
      if (!settings.right_collapsed)
      {
         _modify_panel.draw(_context);
      }
   }
   // before the boxes are updated, so that framing a new sample waits for its box
   partplacing::drawChoice(_context);
   settleGears();
   showLiveClock();
   // Invalidate edited boxes before the renderer reads them for culling.
   {
      FrameTimer timer(FrameStage::Bounds);
      _scene_bounds.update(_document.scene(), _library, bounds_budget_ms);
   }
   if (_maximized)
   {
      const ImGuiViewport* main = ImGui::GetMainViewport();
      const float top = _toolbar.height();
      ImGui::SetNextWindowPos({main->WorkPos.x, main->WorkPos.y + top});
      ImGui::SetNextWindowSize({main->WorkSize.x, main->WorkSize.y - top - StatusBar::height()});
   }
   _viewport.draw(_context, _maximized);
   if (!_maximized)
   {
      drawExtensionPanels();
      drawCreator();
      for (const char* panel : std::exchange(_focus_panels, {}))
      {
         ImGui::SetWindowFocus(panel);
      }
   }
   _shadertoy_dialog.draw(_context, _toolbar.height());
   _stl_dialog.draw(_context, _sampler);
   _retopology.draw(_context, _sampler);
   _print_dialog.draw(_context, _sampler);
   for (const char* panel : _how_to_guide.draw(_context, _viewport.camera()))
   {
      _focus_panels.push_back(panel);
   }
   _how_to_page.draw(_context);
   _shortcuts.draw();
   _about.draw();
   _finder.draw(_context);
   _log.draw();
   _user_part_dialog.draw(_context);
   drawUnsavedCreatorPrompt();
   drawUnsavedChangesPrompt();
   _status_bar.draw(_context, _stl_dialog.progress());

   handleShortcuts();
   if (const std::string task = std::exchange(_context.how_to_request, {}); task == howto::first_model)
   {
      runOrAskToSave(PendingAction::FirstModel);
   }
   else
   {
      startHowTo(task);
   }
   for (const Command command : _commands.take())
   {
      run(command);
   }
   if (_context.active_tool.empty())
   {
      // A tool switched off in the middle of an edit leaves the edit as it is, as one undo step.
      _context.tool_busy = false;
   }
   _document.validateSelection();
   if (_document.primary() != -1)
   {
      _context.surrounding.reset();
   }
   settleGears();  // before the edit becomes an undo step
   _document.endFrame(ImGui::IsAnyItemActive() || _viewport.isInteracting() || _context.tool_busy);
   updateTitle();
}

void Editor::showLiveClock()
{
   constexpr double seconds_between_steps = 1.0;  // every step draws the scene again, all day long: easy on the graphics card
   const double now = ImGui::GetTime();
   if (!_context.live_clock || (now - _clock_shown_at < seconds_between_steps))
   {
      return;
   }
   _clock_shown_at = now;
   const double seconds = geartrain::secondsSinceMidnight();
   if (geartrain::clockMoved(_document.scene(), seconds))
   {
      _document.showWithoutUndo([&](Scene& scene) { geartrain::showTime(scene, _library, seconds); });
      _context.animated_revision = _document.revision();
   }
}

void Editor::settleGears()
{
   const int revision = _document.revision();
   // while the timeline shows a time, only the turns follow it, as in films and in the Shadertoy export
   if ((revision == _settled_revision) || (revision == _context.animated_revision))
   {
      return;
   }
   if (geartrain::settle(_document.scene(), _library))
   {
      _document.touch();
   }
   _settled_revision = _document.revision();
}

void Editor::drawDockspace()
{
   const ImGuiViewport* main = ImGui::GetMainViewport();
   const float top = _toolbar.height();
   ImGui::SetNextWindowPos({main->WorkPos.x, main->WorkPos.y + top});
   ImGui::SetNextWindowSize({main->WorkSize.x, main->WorkSize.y - top - StatusBar::height()});
   ImGui::SetNextWindowViewport(main->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                  ImGuiWindowFlags_NoNavFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().app_background);
   ImGui::Begin("##dockspace", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
   // The id names the layout version, so a changed set of panels gets its own default layout.
   const ImGuiID dock_id = ImGui::GetID("main_dockspace_v5");
   if (_reset_layout || (ImGui::DockBuilderGetNode(dock_id) == nullptr))
   {
      buildDefaultLayout(dock_id);
      _reset_layout = false;
   }
   else if (_layout_scale != theme::scale())
   {
      // A saved layout comes from the last run, at the interface size that was saved with it.
      if (_layout_scale > 0.0f)
      {
         scalePanelsAroundViewport(ImGui::DockBuilderGetNode(dock_id), theme::scale() / _layout_scale);
      }
      _layout_scale = theme::scale();
   }
   // Keep the dock nodes and their saved split sizes intact while their windows are inactive.
   const float strip = _maximized ? 0.0f : ImGui::GetFrameHeight();
   const float width = ImGui::GetWindowWidth();
   if (!_maximized)
   {
      auto edge = [this, strip](float x, bool& collapsed, ImGuiDir direction, const char* label, std::initializer_list<const char*> panels)
      {
         ImGui::PushID(label);
         ImGui::SetCursorPos({x, 0});
         if (ImGui::ArrowButton("##toggle", direction))
         {
            collapsed = !collapsed;
         }
         ImGui::SetItemTooltip("%s panels", label);
         if (collapsed)
         {
            float y = strip;
            for (const char* panel : panels)
            {
               ImGui::SetCursorPos({x, y});
               const std::string title(panel);
               const std::string icon = title.substr(0, title.find("  "));
               if (ImGui::Button(icon.c_str(), {strip, strip}))
               {
                  collapsed = false;
                  _focus_panels = {panel};
               }
               ImGui::SetItemTooltip("%s", title.substr(icon.size() + 2, title.find("###") - icon.size() - 2).c_str());
               y += strip;
            }
         }
         ImGui::PopID();
      };
      edge(
         0,
         _settings.left_collapsed,
         _settings.left_collapsed ? ImGuiDir_Right : ImGuiDir_Left,
         _settings.left_collapsed ? "Expand left" : "Collapse left",
         {panel_names::create, panel_names::library, panel_names::materials, panel_names::scene}
      );
      edge(
         width - strip,
         _settings.right_collapsed,
         _settings.right_collapsed ? ImGuiDir_Left : ImGuiDir_Right,
         _settings.right_collapsed ? "Expand right" : "Collapse right",
         {panel_names::modify}
      );
   }
   ImGui::SetCursorPos({strip, 0});
   ImGui::DockSpace(dock_id, {std::max(1.0f, width - 2 * strip), 0}, ImGuiDockNodeFlags_NoWindowMenuButton);
   ImGui::End();
}

void Editor::drawCreator()
{
   auto result = _creator.draw(_context);
   // the library moves its nodes in memory when one is added, so this waits until the panels that list them are drawn
   if (result.saved)
   {
      addSavedNode(std::move(*result.saved));
   }
   if (const NodeType* removed = _library.find(result.removed_id))
   {
      // undo may bring back an object that uses it, so it stays known until the program ends, out of every list
      auto node = *removed;
      node.hidden = true;
      _library.add(std::move(node));
   }
   const NodeType* used = _library.find(result.used_id);
   if (used == nullptr)
   {
      return;
   }
   if (used->kind == NodeKind::Material)
   {
      for (const int id : scenecommands::topLevelSelection(_document))
      {
         scenecommands::applyMaterial(_document, _library, id, *used, false);
      }
   }
   else
   {
      const auto mode = used->cutter ? BooleanMode::Subtract : BooleanMode::Union;
      modelingtools::createObject(_context, *used, mode, _context.focus_point());
   }
   _focus_panels = {panel_names::viewport};
}

void Editor::addSavedNode(NodeType node)
{
   const NodeType* known = _library.find(node.id);
   const auto before = known ? std::optional(*known) : std::nullopt;
   _library.add(node);
   if (before)
   {
      // objects keep their values by position, and the node's parameters may have moved
      _document.changeEveryState([&](Scene& scene) { nodeedit::matchParameters(scene, *before, node); });
   }
}

void Editor::drawUnsavedCreatorPrompt()
{
   if (std::exchange(_ask_about_creator, false))
   {
      ImGui::OpenPopup(unsaved_creator_popup);
   }
   ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   if (!ImGui::BeginPopupModal(unsaved_creator_popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   ImGui::Text("Save %s in the Creator first?", _creator.name().c_str());
   const auto problem = _creator.saveProblem();
   ImGui::TextDisabled("%s", problem.empty() ? "Without saving, its changes are lost." : problem.c_str());
   ImGui::Spacing();
   bool go_on = false;
   ImGui::BeginDisabled(!problem.empty());
   if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Save"))
   {
      ImGui::CloseCurrentPopup();
      if (auto node = _creator.save(_context))
      {
         addSavedNode(std::move(*node));
         go_on = true;
      }
      else
      {
         _context.focus_creator = true;  // it says what went wrong
      }
   }
   ImGui::EndDisabled();
   ImGui::SameLine();
   if (ImGui::Button("Don't Save"))
   {
      ImGui::CloseCurrentPopup();
      _creator.dropChanges();
      go_on = true;
   }
   ImGui::SameLine();
   if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
      _maximized = false;
      _context.focus_creator = true;
   }
   ImGui::EndPopup();
   if (go_on)
   {
      requestQuit();
   }
}

void Editor::drawExtensionPanels()
{
   for (const PanelExtension& panel : _extensions.panels())
   {
      if ((panel.slot == DockSlot::Left && _settings.left_collapsed) || (panel.slot == DockSlot::Right && _settings.right_collapsed) ||
          (panel.slot == DockSlot::Bottom && !_settings.show_timeline))
      {
         continue;
      }
      // No close button: a module's panel must never get lost; Reset layout brings it back to its place.
      if (ImGui::Begin(panel.title.c_str()) && panel.draw)
      {
         panel.draw(_context);
      }
      ImGui::End();
   }
}

void Editor::handleToolShortcuts()
{
   for (const ViewportToolExtension& tool : _extensions.viewportTools())
   {
      // Single letters only; tools with other shortcuts handle their keys themselves.
      const bool letter = (tool.shortcut.size() == 1) && (tool.shortcut[0] >= 'A') && (tool.shortcut[0] <= 'Z');
      if (letter && pressed(static_cast<ImGuiKey>(ImGuiKey_A + (tool.shortcut[0] - 'A'))))
      {
         _context.active_tool = (_context.active_tool == tool.id) ? std::string() : tool.id;
      }
   }
}

void Editor::buildDefaultLayout(unsigned int dockspace_id)
{
   const ImVec2 size = ImGui::GetMainViewport()->WorkSize;
   const float left = std::clamp(size.x * left_share, theme::px(left_width_min), theme::px(left_width_max)) / size.x;
   const float right = std::clamp(size.x * right_share, theme::px(right_width_min), theme::px(right_width_max)) / size.x;
   _layout_scale = theme::scale();

   ImGui::DockBuilderRemoveNode(dockspace_id);
   ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
   ImGui::DockBuilderSetNodeSize(dockspace_id, size);
   ImGuiID center = dockspace_id;
   ImGuiID left_node = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, left, nullptr, &center);
   const ImGuiID right_node =
      ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, std::min(right / (1.0f - left), max_panel_share), nullptr, &center);
   const ImGuiID outliner_node = ImGui::DockBuilderSplitNode(left_node, ImGuiDir_Down, 1.0f - create_share, nullptr, &left_node);
   ImGui::DockBuilderDockWindow(panel_names::create, left_node);
   ImGui::DockBuilderDockWindow(panel_names::library, left_node);
   ImGui::DockBuilderDockWindow(panel_names::materials, left_node);
   ImGui::DockBuilderDockWindow(panel_names::scene, outliner_node);
   ImGui::DockBuilderDockWindow(panel_names::modify, right_node);
   // The bottom strip is split off before the viewport docks, so the viewport keeps the top part.
   const bool has_bottom =
      std::ranges::any_of(_extensions.panels(), [](const PanelExtension& panel) { return panel.slot == DockSlot::Bottom; });
   const float bottom = std::min(theme::px(bottom_height) / size.y, 0.4f);
   const ImGuiID bottom_node = has_bottom ? ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, bottom, nullptr, &center) : 0;
   ImGui::DockBuilderDockWindow(panel_names::viewport, center);
   for (const PanelExtension& panel : _extensions.panels())
   {
      ImGuiID node = center;
      switch (panel.slot)
      {
         case DockSlot::Left:
            node = outliner_node;
            break;
         case DockSlot::Right:
            node = right_node;
            break;
         case DockSlot::Bottom:
            node = bottom_node;
            break;
         case DockSlot::Center:
            break;
      }
      ImGui::DockBuilderDockWindow(panel.title.c_str(), node);
   }
   ImGui::DockBuilderFinish(dockspace_id);
   // The last panel docked into a strip shows first; the bottom strip should open on the first one registered,
   // the Timeline, not on Plugins.
   focusTimeline();
}

void Editor::focusTimeline()
{
   const auto first_bottom = std::ranges::find(_extensions.panels(), DockSlot::Bottom, &PanelExtension::slot);
   if (first_bottom != _extensions.panels().end())
   {
      _focus_panels = {first_bottom->title.c_str()};
   }
}

void Editor::handleShortcuts()
{
   const ImGuiIO& io = ImGui::GetIO();
   const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
   if (io.WantTextInput || popup_open || (!_maximized && _creator.isFocused()))
   {
      return;
   }
   struct Binding
   {
      ImGuiKey key;
      bool ctrl;
      bool shift;
      bool alt;
      Command command;
   };
   static const Binding bindings[] = {
      {ImGuiKey_N, true, false, false, Command::NewScene},
      {ImGuiKey_O, true, false, false, Command::OpenScene},
      {ImGuiKey_S, true, false, false, Command::SaveScene},
      {ImGuiKey_S, true, true, false, Command::SaveSceneAs},
      {ImGuiKey_Z, true, false, false, Command::Undo},
      {ImGuiKey_Y, true, false, false, Command::Redo},
      {ImGuiKey_Z, true, true, false, Command::Redo},
      {ImGuiKey_G, true, false, false, Command::Group},
      {ImGuiKey_G, true, true, false, Command::Ungroup},
      {ImGuiKey_D, true, false, false, Command::Duplicate},
      {ImGuiKey_A, true, false, false, Command::SelectAll},
      {ImGuiKey_I, true, false, false, Command::InvertSelection},
      {ImGuiKey_Delete, false, false, false, Command::Delete},
      {ImGuiKey_Q, false, false, false, Command::ToolSelect},
      {ImGuiKey_W, false, false, false, Command::ToolMove},
      {ImGuiKey_E, false, false, false, Command::ToolRotate},
      {ImGuiKey_R, false, false, false, Command::ToolScale},
      {ImGuiKey_X, false, false, false, Command::ToggleGizmoSpace},
      {ImGuiKey_S, false, false, false, Command::ToggleSnap},
      {ImGuiKey_P, false, false, false, Command::ViewPerspective},
      {ImGuiKey_T, false, false, false, Command::ViewTop},
      {ImGuiKey_B, false, false, false, Command::ViewBottom},
      {ImGuiKey_F, false, false, false, Command::ViewFront},
      {ImGuiKey_L, false, false, false, Command::ViewLeft},
      {ImGuiKey_Z, false, false, false, Command::ZoomExtents},
      {ImGuiKey_Z, false, true, false, Command::ZoomSelected},
      {ImGuiKey_W, false, false, true, Command::MaximizeViewport},
      {ImGuiKey_G, false, false, false, Command::ToggleGrid},
      {ImGuiKey_D, false, false, false, Command::ToggleDraftShading},
      {ImGuiKey_M, false, true, false, Command::ToggleMatcap},
      {ImGuiKey_F, true, false, false, Command::ShowFinder},
      {ImGuiKey_E, true, false, false, Command::ExportShadertoy},
      {ImGuiKey_E, true, true, false, Command::ExportStl},
      {ImGuiKey_F1, false, false, false, Command::ShowShortcuts},
   };
   // While a viewport tool runs, Esc belongs to it (cancel), not to the selection.
   if (_context.active_tool.empty() && pressed(ImGuiKey_Escape))
   {
      _commands.post(Command::SelectNone);
   }
   handleToolShortcuts();
   const ViewportToolExtension* tool = _extensions.findTool(_context.active_tool);
   for (const Binding& binding : bindings)
   {
      // Some tools take Delete for themselves, e.g. Edit points removes the picked point rather than the object.
      const bool tool_owns_key = (binding.command == Command::Delete) && (tool != nullptr) && tool->owns_delete_key;
      if (!tool_owns_key && pressed(binding.key, binding.ctrl, binding.shift, binding.alt))
      {
         _commands.post(binding.command);
      }
   }
   _viewport.handleNudgeKeys(_context);
}

void Editor::run(Command command)
{
   switch (command)
   {
      case Command::NewScene:
         runOrAskToSave(PendingAction::NewScene);
         break;
      case Command::OpenScene:
         runOrAskToSave(PendingAction::OpenScene);
         break;
      case Command::SaveScene:
         saveScene(false);
         break;
      case Command::SaveSceneAs:
         saveScene(true);
         break;
      case Command::Quit:
         requestQuit();
         break;
      case Command::Undo:
         _document.undo();
         break;
      case Command::Redo:
         _document.redo();
         break;
      case Command::Group:
         scenecommands::groupSelection(_document, _library);
         break;
      case Command::Ungroup:
         scenecommands::ungroupSelection(_document);
         break;
      case Command::Duplicate:
         scenecommands::duplicateSelection(_document);
         break;
      case Command::SaveAsPart:
         if (!_document.selection().empty())
         {
            _context.part_request = PartRequest{};
         }
         break;
      case Command::Delete:
         scenecommands::deleteSelection(_document);
         break;
      case Command::SelectAll:
         _document.selectAll();
         break;
      case Command::InvertSelection:
         _document.invertSelection();
         break;
      case Command::SelectNone:
         _document.select(-1);
         _context.surrounding.reset();
         break;
      case Command::ToolSelect:
         _context.tool = Tool::Select;
         _context.active_tool.clear();
         break;
      case Command::ToolMove:
         _context.tool = Tool::Move;
         _context.active_tool.clear();
         break;
      case Command::ToolRotate:
         _context.tool = Tool::Rotate;
         _context.active_tool.clear();
         break;
      case Command::ToolScale:
         _context.tool = Tool::Scale;
         _context.active_tool.clear();
         break;
      case Command::ToggleGizmoSpace:
         _settings.gizmo_local = !_settings.gizmo_local;
         break;
      case Command::ToggleSnap:
         _settings.snap_enabled = !_settings.snap_enabled;
         break;
      case Command::ViewPerspective:
         _viewport.setView(ViewPreset::Perspective);
         break;
      case Command::ViewTop:
         _viewport.setView(ViewPreset::Top);
         break;
      case Command::ViewBottom:
         _viewport.setView(ViewPreset::Bottom);
         break;
      case Command::ViewFront:
         _viewport.setView(ViewPreset::Front);
         break;
      case Command::ViewLeft:
         _viewport.setView(ViewPreset::Left);
         break;
      case Command::ZoomExtents:
         _viewport.zoomExtents(_context);
         break;
      case Command::ZoomSelected:
         _viewport.zoomSelected(_context);
         break;
      case Command::MaximizeViewport:
         _maximized = !_maximized;
         break;
      case Command::ToggleGrid:
         _settings.show_grid = !_settings.show_grid;
         break;
      case Command::ToggleCameraGuides:
         _settings.show_camera_guides = !_settings.show_camera_guides;
         break;
      case Command::AddSky:
         _document.scene().picture.sky.enabled = true;
         showSurrounding(Surrounding::Sky);
         break;
      case Command::AddWater:
         _document.scene().picture.water.enabled = true;
         showSurrounding(Surrounding::Water);
         break;
      case Command::ToggleDraftShading:
         _settings.draft_shading = !_settings.draft_shading;
         break;
      case Command::ToggleDraftWhileDragging:
         _settings.draft_while_dragging = !_settings.draft_while_dragging;
         break;
      case Command::ToggleMatcap:
         _settings.matcap_display = !_settings.matcap_display;
         _settings.cost_display = false;
         _settings.surface_check_display = false;
         break;
      case Command::ToggleCostView:
         _settings.cost_display = !_settings.cost_display;
         _settings.surface_check_display = false;
         break;
      case Command::ToggleSurfaceCheck:
         _settings.surface_check_display = !_settings.surface_check_display;
         _settings.cost_display = false;
         break;
      case Command::TogglePrintChecks:
         _settings.print_checks = !_settings.print_checks;
         break;
      case Command::ExportShadertoy:
         _how_to_guide.exportOpened();
         _shadertoy_dialog.open(_viewport.camera(), _document.scene());
         break;
      case Command::ExportStl:
         _stl_dialog.open(_context, _sampler);
         _how_to_guide.exportOpened();
         break;
      case Command::PrintLayout:
         _how_to_guide.exportOpened();
         _print_dialog.open(_context);
         break;
      case Command::ShowCreator:
         _maximized = false;
         _context.focus_creator = true;
         break;
      case Command::ShowRetopology:
         _context.show_retopology = !_context.show_retopology;
         break;
      case Command::ToggleReferences:
         _context.show_references = !_context.show_references;
         break;
      case Command::ToggleTimeline:
         _settings.show_timeline = !_settings.show_timeline;
         _maximized = _maximized && !_settings.show_timeline;
         _context.animation_playing = false;
         if (_settings.show_timeline)
         {
            focusTimeline();
         }
         break;
      case Command::ShowFinder:
         _finder.show();
         break;
      case Command::ShowHowTo:
         _how_to_page.show();
         break;
      case Command::ShowAbout:
         _about.show();
         break;
      case Command::ShowLog:
         _log.show();
         break;
      case Command::ShowShortcuts:
         _shortcuts.show();
         break;
      case Command::ResetLayout:
         _maximized = false;
         _settings.view_count = 1;
         _settings.left_collapsed = false;
         _settings.right_collapsed = false;
         _settings.show_timeline = false;
         _context.animation_playing = false;
         _reset_layout = true;
         break;
   }
}

void Editor::showSurrounding(Surrounding surrounding)
{
   _document.touch();
   _document.select(-1);
   _context.surrounding = surrounding;
}

void Editor::showPropertiesPage(PropertiesPage page)
{
   _context.properties_page = page;
}

void Editor::runOrAskToSave(PendingAction action)
{
   _pending = action;
   if (_document.isModified())
   {
      _ask_to_save = true;
      return;
   }
   runPending();
}

void Editor::startHowTo(const std::string& id)
{
   const howto::Task* task = howto::find(id);
   if (task == nullptr)
   {
      return;
   }
   // the guide points at the panels, so they have to be there
   _maximized = false;
   _settings.left_collapsed = false;
   _settings.right_collapsed = false;
   _how_to_guide.start(_context, _viewport.camera(), *task);
}

void Editor::runPending()
{
   const PendingAction action = std::exchange(_pending, PendingAction::None);
   switch (action)
   {
      case PendingAction::NewScene:
         newScene();
         break;
      case PendingAction::FirstModel:
         newScene();
         startHowTo(howto::first_model);
         break;
      case PendingAction::OpenScene:
         openScene();
         break;
      case PendingAction::OpenRecent:
         openScene(_pending_path);
         break;
      case PendingAction::Quit:
         _quit = true;
         break;
      case PendingAction::None:
         break;
   }
}

void Editor::drawUnsavedChangesPrompt()
{
   if (_ask_to_save)
   {
      ImGui::OpenPopup(unsaved_popup);
      _ask_to_save = false;
   }
   ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   if (!ImGui::BeginPopupModal(unsaved_popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   const std::string name = _document.path().empty() ? std::string(untitled_name) : pathToUtf8(_document.path().filename());
   ImGui::Text("Save the changes to %s first?", name.c_str());
   ImGui::TextDisabled("Without saving, the changes are lost.");
   ImGui::Spacing();
   if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Save"))
   {
      ImGui::CloseCurrentPopup();
      if (saveScene(false))
      {
         runPending();
      }
      else
      {
         _pending = PendingAction::None;
      }
   }
   ImGui::SameLine();
   if (ImGui::Button("Don't Save"))
   {
      ImGui::CloseCurrentPopup();
      runPending();
   }
   ImGui::SameLine();
   if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
      _pending = PendingAction::None;
   }
   ImGui::EndPopup();
}

void Editor::newScene()
{
   _document.reset(Scene(), {});
   _context.surrounding.reset();
}

bool Editor::fileDialogsWork()
{
   if (const auto problem = fileDialogProblem())
   {
      _log.add(LogWindow::Level::Error, *problem);
      _log.show();
      return false;
   }
   return true;
}

void Editor::openScene()
{
   if (!fileDialogsWork())
   {
      return;
   }
   if (const auto path = askForFileToOpen(FileKind::Scene, browserfiles::scene_requester))
   {
      openScene(*path);
   }
}

void Editor::openScene(const std::filesystem::path& path)
{
   Scene scene;
   std::string error;
   if (!loadScene(path, _library, scene, error))
   {
      _log.add(LogWindow::Level::Error, "Could not open " + pathToUtf8(path) + ": " + error);
      return;
   }
   _document.reset(scene, path);
   _scene_time = lastWriteTime(path).value_or(std::filesystem::file_time_type{});
   _context.surrounding.reset();
   _settings.addRecentFile(path);
   // a scene that moves shows how
   _settings.show_timeline = _settings.show_timeline || !scene.animation.tracks.empty();
   saveSettings();
   _viewport.frameModelOfNextScene();
}

void Editor::reloadSceneIfChanged()
{
   // Reading the file every frame would cost more than it is worth, and a scene that is
   // reloaded six times a second would rebuild its shader just as often.
   if (++_watch_frames < watch_every_frames)
   {
      return;
   }
   _watch_frames = 0;
   const std::filesystem::path& path = _document.path();
   if (path.empty() || _document.isModified())
   {
      return;
   }
   const auto stamp = lastWriteTime(path);
   if (!stamp.has_value() || (*stamp == _scene_time))
   {
      return;
   }
   _scene_time = *stamp;
   Scene scene;
   std::string error;
   if (!loadScene(path, _library, scene, error))
   {
      _log.add(LogWindow::Level::Error, "Could not reload " + pathToUtf8(path) + ": " + error);
      return;
   }
   _document.reset(scene, path);
   _log.add(LogWindow::Level::Info, "Reloaded " + pathToUtf8(path) + ", the file changed on disk");
}

bool Editor::saveScene(bool choose_path)
{
   std::filesystem::path path = _document.path();
   if (choose_path || !reachesUser(path))
   {
      if (!fileDialogsWork())
      {
         return false;
      }
      const std::wstring suggestion = path.empty() ? std::wstring(L"scene.isoform") : path.filename().wstring();
      const auto chosen = askForFileToSave(FileKind::Scene, suggestion);
      if (!chosen.has_value())
      {
         return false;
      }
      path = *chosen;
   }
   std::string error;
   if (!::saveScene(path, _document.scene(), _library, error))
   {
      _log.add(LogWindow::Level::Error, "Could not save " + pathToUtf8(path) + ": " + error);
      return false;
   }
   _document.markSaved(path);
   _scene_time = lastWriteTime(path).value_or(std::filesystem::file_time_type{});
   _settings.addRecentFile(path);
   saveSettings();
   return true;
}

std::optional<std::filesystem::path> Editor::saveSceneCopy(const std::filesystem::path& folder)
{
   std::error_code ignored;
   std::filesystem::create_directories(folder, ignored);
   const auto name = _document.path().empty() ? std::filesystem::path("scene.isoform") : _document.path().filename();
   const auto path = folder / name;
   std::string error;
   if (!::saveScene(path, _document.scene(), _library, error))
   {
      _log.add(LogWindow::Level::Error, "Could not keep a copy of the scene: " + error);
      return std::nullopt;
   }
   return path;
}

void Editor::updateTitle()
{
   const std::string name = _document.path().empty() ? std::string(untitled_name) : pathToUtf8(_document.path().filename());
   const std::string title = name + (_document.isModified() ? "*" : "") + " - " + program_name;
   if ((title != _title) && (_window != nullptr))
   {
      _title = title;
      glfwSetWindowTitle(_window, title.c_str());
   }
}
