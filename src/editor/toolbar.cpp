#include "editor/toolbar.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>

#include "core/matcaps.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "gpu/gl.h"
#include "gpu/image.h"

namespace
{
constexpr float toolbar_padding = 5.0f;
constexpr float group_gap = 14.0f;
constexpr float button_gap = 3.0f;
constexpr float snap_field_width = 94.0f;
constexpr float angle_field_width = 62.0f;
constexpr float unit_field_width = 64.0f;
constexpr float min_grid_snap_mm = 0.01f;
constexpr float max_grid_snap_mm = 1000.0f;
constexpr float grid_snap_speed = 0.05f;
constexpr float shading_field_width = 92.0f;
constexpr float matcap_thumbnail_size = 56.0f;
constexpr int matcap_thumbnails_per_row = 3;
constexpr float angle_choices[] = {1.0f, 5.0f, 15.0f, 45.0f, 90.0f};

// the picture of a built-in MatCap as a texture for the picker; made on first use and kept while the program runs
ImTextureID matcapThumbnail(std::string_view name)
{
   static std::map<std::string, GLuint, std::less<>> textures;
   auto found = textures.find(name);
   if (found == textures.end())
   {
      GLuint texture = 0;
      const auto image = decodePixels(matcapImage(name));
      if (!image.rgba.empty())
      {
         glCreateTextures(GL_TEXTURE_2D, 1, &texture);
         glTextureStorage2D(texture, 1, GL_RGBA8, image.width, image.height);
         glTextureSubImage2D(texture, 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
         glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
         glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      }
      found = textures.emplace(std::string(name), texture).first;
   }
   return static_cast<ImTextureID>(static_cast<std::intptr_t>(found->second));
}

// the viewport's shading: Lit (scene lights and materials) or a MatCap picked from its picture
void shadingPicker(EditorContext& context)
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
   ImGui::SameLine();
   ImGui::SetNextItemWidth(theme::px(shading_field_width));
   if (ImGui::BeginCombo("##shading", preview.c_str(), ImGuiComboFlags_HeightLarge))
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
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Lit: the scene's lights, shadows and materials. MatCap: every surface coloured from a picture of a lit ball, as in "
      "sculpting apps, so the form reads clearly; it skips shadows and occlusion, so big scenes draw faster (M toggles it). Checker: "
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

// A button for a command: its icon, with the name in the tooltip.
void commandButton(EditorContext& context, Command command, bool active, bool enabled, const char* explanation = "")
{
   const CommandInfo& info = commandInfo(command);
   ImGui::SameLine();
   ImGui::BeginDisabled(!enabled);
   ImGui::PushID(static_cast<int>(command));
   const bool clicked = widgets::toolButton(info.icon, active, "");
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
   if (widgets::toolButton(tool.icon.c_str(), active, ""))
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

// A button for a module's menu item that asked to be on the toolbar.
void menuItemButton(EditorContext& context, const MenuItemExtension& item)
{
   ImGui::SameLine();
   ImGui::PushID(item.menu_path.c_str());
   const bool enabled = !item.is_enabled || item.is_enabled(context);
   ImGui::BeginDisabled(!enabled);
   const std::string label = item.menu_path.substr(item.menu_path.rfind('/') + 1);
   const bool clicked = widgets::toolButton(item.icon.c_str(), false, "");
   ImGui::EndDisabled();
   ImGui::PopID();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
   {
      std::string text = label;
      text += item.shortcut.empty() ? "" : ("  (" + item.shortcut + ")");
      text += item.tooltip.empty() ? "" : ("\n" + item.tooltip);
      ImGui::SetTooltip("%s", text.c_str());
   }
   if (clicked && item.run)
   {
      item.run(context);
   }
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

void Toolbar::draw(EditorContext& context, ViewPreset view, bool viewport_maximized)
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
   commandButton(context, Command::NewScene, false, true, "Starts an empty scene");
   commandButton(context, Command::OpenScene, false, true, "Opens an .isoform scene");
   commandButton(context, Command::SaveScene, false, true, "Saves the scene");
   startGroup();
   commandButton(context, Command::Undo, false, document.canUndo());
   commandButton(context, Command::Redo, false, document.canRedo());
   startGroup();
   commandButton(
      context, Command::ToolSelect, context.active_tool.empty() && (context.tool == Tool::Select), true, "Select objects only; no gizmo"
   );
   commandButton(
      context, Command::ToolMove, context.active_tool.empty() && (context.tool == Tool::Move), true, "Arrow keys nudge in the view plane"
   );
   commandButton(
      context, Command::ToolRotate, context.active_tool.empty() && (context.tool == Tool::Rotate), true, "Arrow keys turn by 15 degrees"
   );
   commandButton(
      context, Command::ToolScale, context.active_tool.empty() && (context.tool == Tool::Scale), true, "Up/Down arrows scale by 10 %"
   );
   commandButton(
      context,
      Command::ToggleGizmoSpace,
      context.settings.gizmo_local,
      true,
      context.settings.gizmo_local ? "Gizmo axes: Local (follow the object). Click for World." : "Gizmo axes: World. Click for Local."
   );
   startGroup();
   if (context.extensions != nullptr)
   {
      for (const ViewportToolExtension& tool : context.extensions->viewportTools())
      {
         if (tool.show_in_toolbar)
         {
            toolButton(context, tool);
         }
      }
      startGroup();
   }
   commandButton(
      context,
      Command::ToggleSnap,
      context.settings.snap_enabled,
      true,
      "Snap moves to the step and turns to the angle; Ctrl while dragging inverts it"
   );
   ImGui::SameLine();
   ImGui::SetNextItemWidth(theme::px(snap_field_width));
   const float per_unit = static_cast<float>(millimetresPerUnit(context.settings.display_unit));
   float shown_step = context.settings.grid_snap_mm / per_unit;
   const std::string step_format = std::string("%.2f ") + unitSuffix(context.settings.display_unit);
   widgets::NumberSpec snap_step;
   snap_step.format = step_format.c_str();
   snap_step.speed = grid_snap_speed;
   snap_step.step = stepSize(ParameterUnit::Length, min_grid_snap_mm, max_grid_snap_mm, 0.0f, StepSnap{}) / per_unit;
   snap_step.min_value = min_grid_snap_mm / per_unit;
   snap_step.max_value = max_grid_snap_mm / per_unit;
   if (widgets::numberValue("##grid_snap", &shown_step, 1, snap_step))
   {
      context.settings.grid_snap_mm = shown_step * per_unit;
   }
   widgets::tooltip("Move snap step");
   ImGui::SameLine();
   ImGui::SetNextItemWidth(theme::px(angle_field_width));
   char angle_text[16];
   std::snprintf(angle_text, sizeof(angle_text), "%g\xc2\xb0", context.settings.angle_snap_degrees);
   if (ImGui::BeginCombo("##angle_snap", angle_text, ImGuiComboFlags_NoArrowButton))
   {
      for (const float angle : angle_choices)
      {
         char choice[16];
         std::snprintf(choice, sizeof(choice), "%g\xc2\xb0", angle);
         if (ImGui::Selectable(choice, angle == context.settings.angle_snap_degrees))
         {
            context.settings.angle_snap_degrees = angle;
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip("Rotate snap angle");
   ImGui::SameLine();
   if (widgets::toolButton(
          ICON_FA_LAYER_GROUP,
          context.settings.surface_snap,
          "Snap to surface: new shapes and the Place tool sit on the surface under the cursor, turned to its normal"
       ))
   {
      context.settings.surface_snap = !context.settings.surface_snap;
   }
   startGroup();
   commandButton(context, Command::ViewPerspective, view == ViewPreset::Perspective, true);
   // the same order as the View menu and the viewport's view menu
   commandButton(context, Command::ViewTop, view == ViewPreset::Top, true);
   commandButton(context, Command::ViewBottom, view == ViewPreset::Bottom, true);
   commandButton(context, Command::ViewFront, view == ViewPreset::Front, true);
   commandButton(context, Command::ViewLeft, view == ViewPreset::Left, true);
   commandButton(
      context,
      Command::ZoomExtents,
      false,
      true,
      "Frames the whole model, keeping the view direction (also: double-click the middle button)"
   );
   commandButton(context, Command::ZoomSelected, false, true, "Frames the selected object, keeping the view direction");
   commandButton(
      context, Command::MaximizeViewport, viewport_maximized, true, "Shows only the viewport; click again to bring the panels back"
   );
   commandButton(context, Command::ToggleGrid, context.settings.show_grid, true, "Shows the floor grid");
   commandButton(
      context,
      Command::ToggleDraftShading,
      context.settings.draft_shading,
      true,
      "Quick shading for modelling: no shadows, no ambient occlusion, glass as one flat layer. Exports always use full "
      "shading. View > Draft while dragging uses it only while you drag."
   );
   shadingPicker(context);
   commandButton(
      context,
      Command::TogglePrintChecks,
      context.settings.print_checks,
      true,
      "Colours what a 3D printer struggles with: red overhangs that need support, blue walls that are too thin. "
      "The limits are set in the box that opens in the viewport."
   );
   startGroup();
   ImGui::SameLine();
   ImGui::SetNextItemWidth(theme::px(unit_field_width));
   if (ImGui::BeginCombo("##unit", unitSuffix(context.settings.display_unit)))
   {
      for (const DisplayUnit unit : {DisplayUnit::Millimetre, DisplayUnit::Centimetre, DisplayUnit::Metre, DisplayUnit::Inch})
      {
         if (ImGui::Selectable(unitSuffix(unit), unit == context.settings.display_unit))
         {
            context.settings.display_unit = unit;
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip("Display unit for lengths. The scene is always stored in millimetres.");
   startGroup();
   commandButton(context, Command::ExportShadertoy, false, true, "Exports the scene as a Shadertoy shader");
   commandButton(context, Command::ExportStl, false, true, "Exports a watertight mesh in millimetres for slicers");
   if (context.extensions != nullptr)
   {
      for (const MenuItemExtension& item : context.extensions->menuItems())
      {
         if (item.show_in_toolbar)
         {
            menuItemButton(context, item);
         }
      }
   }
   endGroup();
   _rows = _rows_drawn;
   ImGui::End();
   ImGui::PopStyleVar(4);
}
