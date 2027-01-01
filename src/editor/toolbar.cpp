#include "editor/toolbar.h"
#include "editor/guidemarks.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cstdio>
#include <map>
#include <string>
#include <string_view>

#include "core/matcaps.h"
#include "editor/mainmenu.h"
#include "editor/theme.h"
#include "editor/uitexture.h"
#include "editor/widgets.h"

namespace
{
constexpr float toolbar_padding = 5.0f;
constexpr float group_gap = 8.0f;
constexpr float button_gap = 3.0f;
constexpr float snap_label_width = 78.0f;
constexpr float snap_field_width = 110.0f;
constexpr float angle_field_width = 110.0f;
constexpr float min_grid_snap_mm = 0.01f;
constexpr float max_grid_snap_mm = 1000.0f;
constexpr float grid_snap_speed = 0.05f;
constexpr float display_field_width = 112.0f;
constexpr float matcap_thumbnail_size = 56.0f;
constexpr int matcap_thumbnails_per_row = 3;
constexpr float angle_choices[] = {1.0f, 5.0f, 15.0f, 45.0f, 90.0f};

// the picture of a built-in MatCap as a texture for the picker; made on first use and kept while the program runs
ImTextureID matcapThumbnail(std::string_view name)
{
   static std::map<std::string, ImTextureID, std::less<>> textures;
   auto found = textures.find(name);
   if (found == textures.end())
   {
      found = textures.emplace(std::string(name), uitexture::fromPicture(matcapImage(name))).first;
   }
   return found->second;
}

// a switch in the Display list, with the same name as its menu item
void displaySwitch(EditorContext& context, Command command, bool on)
{
   const CommandInfo& info = commandInfo(command);
   if (ImGui::Checkbox(info.label, &on))
   {
      context.commands.post(command);
   }
}

// how the viewport shows the model: its shading (scene lights and materials, a MatCap, a check) and what is drawn over it
void displayPicker(EditorContext& context)
{
   Settings& settings = context.settings;
   const Matcap* current = nullptr;
   for (const Matcap& matcap : matcaps())
   {
      current = (matcap.name == settings.matcap) ? &matcap : current;
   }
   std::string preview = (settings.matcap_display && (current != nullptr)) ? std::string(current->label) : "Lit";
   preview = settings.cost_display ? "Cost" : preview;
   preview = settings.surface_check_display ? "Checker" : preview;
   preview = std::string(ICON_FA_EYE " ") + preview;
   ImGui::SameLine();
   ImGui::SetNextItemWidth(theme::px(display_field_width));
   if (ImGui::BeginCombo("##display", preview.c_str(), ImGuiComboFlags_HeightLarge))
   {
      const bool overlay = settings.cost_display || settings.surface_check_display;
      if (ImGui::Selectable("Lit: scene lights and materials", !settings.matcap_display && !overlay))
      {
         settings.matcap_display = false;
         settings.cost_display = false;
         settings.surface_check_display = false;
      }
      if (ImGui::Selectable("Checker: how patterns and textures lie on the surface", settings.surface_check_display))
      {
         settings.surface_check_display = true;
         settings.cost_display = false;
      }
      if (ImGui::Selectable("Render cost: where the graphics card spends its time", settings.cost_display))
      {
         settings.cost_display = true;
         settings.surface_check_display = false;
      }
      ImGui::SeparatorText("MatCap");
      const float size = theme::px(matcap_thumbnail_size);
      int index = 0;
      for (const Matcap& matcap : matcaps())
      {
         if ((index % matcap_thumbnails_per_row) != 0)
         {
            ImGui::SameLine();
         }
         ++index;
         const bool chosen = settings.matcap_display && !overlay && (matcap.name == settings.matcap);
         ImGui::PushID(index);
         ImGui::PushStyleColor(ImGuiCol_Button, chosen ? theme::colors().accent : ImVec4(0, 0, 0, 0));
         if (ImGui::ImageButton("##matcap", matcapThumbnail(matcap.name), {size, size}))
         {
            settings.matcap_display = true;
            settings.cost_display = false;
            settings.surface_check_display = false;
            settings.matcap = std::string(matcap.name);
         }
         ImGui::PopStyleColor();
         widgets::tooltip(std::string(matcap.label).c_str());
         ImGui::PopID();
      }
      ImGui::Checkbox("Tint with material colour", &settings.matcap_tint);
      ImGui::SeparatorText("Show");
      displaySwitch(context, Command::ToggleGrid, settings.show_grid);
      displaySwitch(context, Command::ToggleCameraGuides, settings.show_camera_guides);
      displaySwitch(context, Command::TogglePrintChecks, settings.print_checks);
      widgets::tooltip(
         "Colours what a 3D printer struggles with: red overhangs that need support, blue walls that are too thin. "
         "The limits are set in the box that opens in the viewport."
      );
      ImGui::SeparatorText("Speed");
      displaySwitch(context, Command::ToggleDraftShading, settings.draft_shading);
      widgets::tooltip(
         "Quick shading for modelling: no shadows, no ambient occlusion, glass as one flat layer. Exports always use full shading."
      );
      displaySwitch(context, Command::ToggleDraftWhileDragging, settings.draft_while_dragging);
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Display: how the model is drawn here.\n\nLit: the scene's lights, shadows and materials. MatCap: every surface coloured from a "
      "picture of a lit ball, as in "
      "sculpting apps, so the form reads clearly; it skips shadows and occlusion, so big scenes draw faster (Shift+M toggles it). Checker: "
      "squares laid out the way "
      "patterns follow each shape, red where stretched, blue where squeezed, seams as yellow lines. Render cost: a "
      "heat map of the work each pixel takes, blue cheap to red "
      "expensive, with the parts that take the most time."
   );
}

std::string tooltipText(Command command, const char* explanation)
{
   const CommandInfo& info = commandInfo(command);
   std::string text = info.label;
   if (info.shortcut[0] != 0)
   {
      text += std::string("  (") + info.shortcut + ")";
   }
   if (explanation[0] != 0)
   {
      text += std::string("\n") + explanation;
   }
   return text;
}

// A button for a command: its icon and name; undo and redo, which every program shows alike, go without the name.
void commandButton(
   EditorContext& context,
   Command command,
   bool active,
   bool enabled,
   const char* explanation = "",
   const char* name = nullptr
)
{
   const CommandInfo& info = commandInfo(command);
   ImGui::SameLine();
   ImGui::BeginDisabled(!enabled);
   ImGui::PushID(static_cast<int>(command));
   const bool clicked = widgets::labelledToolButton(info.icon, (name != nullptr) ? name : info.label, active);
   ImGui::PopID();
   ImGui::EndDisabled();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
   {
      ImGui::SetTooltip("%s", tooltipText(command, explanation).c_str());
   }
   if (clicked)
   {
      context.commands.post(command);
   }
}

// A button for a module's viewport tool; it toggles the tool.
void toolButton(EditorContext& context, const ViewportToolExtension& tool)
{
   ImGui::SameLine();
   ImGui::PushID(tool.id.c_str());
   const bool active = (context.active_tool == tool.id);
   if (widgets::labelledToolButton(tool.icon.c_str(), tool.name.c_str(), active))
   {
      context.active_tool = active ? std::string() : tool.id;
   }
   ImGui::PopID();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
   {
      std::string text = tool.name;
      text += tool.shortcut.empty() ? "" : ("  (" + tool.shortcut + ")");
      text += tool.tooltip.empty() ? "" : ("\n" + tool.tooltip);
      ImGui::SetTooltip("%s", text.c_str());
   }
}

// A button that opens a list of the menu bar right here, with the same items.
void listButton(EditorContext& context, const char* icon, const char* name, bool active, void (*items)(EditorContext&), const char* tip)
{
   ImGui::SameLine();
   const std::string label = std::string(name) + " " + ICON_FA_CARET_DOWN;
   const std::string popup = std::string("##list_") + name;
   if (widgets::labelledToolButton(icon, label.c_str(), active))
   {
      ImGui::OpenPopup(popup.c_str());
   }
   widgets::tooltip(tip);
   guidemarks::item(std::string("toolbar:") + name);
   if (ImGui::BeginPopup(popup.c_str()))
   {
      items(context);
      ImGui::EndPopup();
   }
}

void snapSettings(EditorContext& context)
{
   Settings& settings = context.settings;
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Move by");
   ImGui::SameLine(theme::px(snap_label_width));
   ImGui::SetNextItemWidth(theme::px(snap_field_width));
   const float per_unit = static_cast<float>(millimetresPerUnit(settings.display_unit));
   float shown_step = settings.grid_snap_mm / per_unit;
   const std::string step_format = std::string("%.2f ") + unitSuffix(settings.display_unit);
   widgets::NumberSpec snap_step;
   snap_step.format = step_format.c_str();
   snap_step.speed = grid_snap_speed;
   snap_step.step = stepSize(ParameterUnit::Length, min_grid_snap_mm, max_grid_snap_mm, 0.0f, StepSnap{}) / per_unit;
   snap_step.min_value = min_grid_snap_mm / per_unit;
   snap_step.max_value = max_grid_snap_mm / per_unit;
   if (widgets::numberValue("##grid_snap", &shown_step, 1, snap_step))
   {
      settings.grid_snap_mm = shown_step * per_unit;
   }
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Turn by");
   ImGui::SameLine(theme::px(snap_label_width));
   ImGui::SetNextItemWidth(theme::px(angle_field_width));
   char angle_text[16];
   std::snprintf(angle_text, sizeof(angle_text), "%g\xc2\xb0", settings.angle_snap_degrees);
   if (ImGui::BeginCombo("##angle_snap", angle_text))
   {
      for (const float angle : angle_choices)
      {
         char choice[16];
         std::snprintf(choice, sizeof(choice), "%g\xc2\xb0", angle);
         if (ImGui::Selectable(choice, angle == settings.angle_snap_degrees))
         {
            settings.angle_snap_degrees = angle;
         }
      }
      ImGui::EndCombo();
   }
   ImGui::Checkbox("Snap to surface", &settings.surface_snap);
   widgets::tooltip("New shapes and Move onto surface sit on the surface under the cursor, turned to its normal");
}

}  // namespace

float Toolbar::height() const
{
   const float rows = static_cast<float>(_rows);
   return rows * ImGui::GetFrameHeight() + (rows - 1.0f) * ImGui::GetStyle().ItemSpacing.y + 2.0f * theme::px(toolbar_padding);
}

void Toolbar::endGroup()
{
   if (_group >= static_cast<int>(_group_widths.size()))
   {
      _group_widths.resize(static_cast<std::size_t>(_group) + 1, 0.0f);
   }
   _group_widths[static_cast<std::size_t>(_group)] = ImGui::GetItemRectMax().x - _group_start;
}

void Toolbar::startGroup()
{
   endGroup();
   ++_group;
   const float width = (_group < static_cast<int>(_group_widths.size())) ? _group_widths[static_cast<std::size_t>(_group)] : 0.0f;
   ImGui::SameLine(0, theme::px(group_gap));
   const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - theme::px(toolbar_padding);
   if (ImGui::GetCursorScreenPos().x + width > right)
   {
      ImGui::NewLine();
      ++_rows_drawn;
   }
   _group_start = ImGui::GetCursorScreenPos().x;
   ImGui::Dummy({0, 0});
}

void Toolbar::draw(EditorContext& context)
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->WorkPos);
   ImGui::SetNextWindowSize({viewport->WorkSize.x, height()});
   ImGui::SetNextWindowViewport(viewport->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(toolbar_padding), theme::px(toolbar_padding)});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(button_gap), ImGui::GetStyle().ItemSpacing.y});
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().app_background);
   ImGui::Begin("##toolbar", nullptr, flags);
   ImGui::PopStyleColor();

   Document& document = context.document;
   _group = 0;
   _rows_drawn = 1;
   _group_start = ImGui::GetCursorScreenPos().x;
   ImGui::Dummy({0, 0});
   commandButton(context, Command::SaveScene, false, true, "Saves the scene");
   commandButton(context, Command::Undo, false, document.canUndo(), "", "");
   commandButton(context, Command::Redo, false, document.canRedo(), "", "");
   startGroup();
   const bool transforms = context.active_tool.empty();
   commandButton(context, Command::ToolSelect, transforms && (context.tool == Tool::Select), true, "Select objects only; no handles");
   commandButton(context, Command::ToolMove, transforms && (context.tool == Tool::Move), true, "Arrow keys nudge in the view plane");
   commandButton(context, Command::ToolRotate, transforms && (context.tool == Tool::Rotate), true, "Arrow keys turn by 15 degrees");
   commandButton(context, Command::ToolScale, transforms && (context.tool == Tool::Scale), true, "Up/Down arrows scale by 10 %");
   commandButton(
      context,
      Command::ToggleGizmoSpace,
      false,
      true,
      context.settings.gizmo_local ? "The handles follow the object's own directions. Click for the directions of the world."
                                   : "The handles follow the directions of the world. Click for the object's own.",
      context.settings.gizmo_local ? "Local" : "World"
   );
   startGroup();
   commandButton(
      context,
      Command::ToggleSnap,
      context.settings.snap_enabled,
      true,
      "Snap moves to the step and turns to the angle; Ctrl while dragging inverts it"
   );
   ImGui::SameLine(0, 0);
   if (widgets::toolButton(ICON_FA_CARET_DOWN, false, "Snap steps, and snap to surface"))
   {
      ImGui::OpenPopup("##snap_settings");
   }
   if (ImGui::BeginPopup("##snap_settings"))
   {
      snapSettings(context);
      ImGui::EndPopup();
   }
   startGroup();
   const ViewportToolExtension* tool = (context.extensions != nullptr) ? context.extensions->findTool(context.active_tool) : nullptr;
   if (context.extensions != nullptr)
   {
      for (const ViewportToolExtension& extension : context.extensions->viewportTools())
      {
         if (extension.show_in_toolbar)
         {
            toolButton(context, extension);
         }
      }
   }
   const bool listed_tool_runs = (tool != nullptr) && !tool->show_in_toolbar && !tool->started_by_panel;
   listButton(
      context,
      ICON_FA_SCREWDRIVER_WRENCH,
      "Tools",
      listed_tool_runs,
      moreToolItems,
      "Tubes, copies along a line, scatter, drop to ground, sculpt and skeleton conversion, retopology"
   );
   startGroup();
   commandButton(
      context, Command::ZoomExtents, false, true, "Shows the whole model, keeping the view direction (also: double-click the middle button)"
   );
   guidemarks::item("toolbar:Frame all");
   displayPicker(context);
   startGroup();
   commandButton(
      context,
      Command::ToggleTimeline,
      context.settings.show_timeline,
      true,
      "Opens the Timeline under the viewport, to let things move over time",
      "Animate"
   );
   listButton(context, ICON_FA_FILE_EXPORT, "Export", false, exportItems, "3D printing, game assets and Shadertoy");
   commandButton(
      context, Command::ShowFinder, false, true, "Type what you want to do: it runs any command and shows where it lives", "Find"
   );
   endGroup();
   _rows = _rows_drawn;
   ImGui::End();
   ImGui::PopStyleVar(4);
}
