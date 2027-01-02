#include "editor/mainmenu.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "core/filepaths.h"
#include "editor/editoricons.h"
#include "editor/filedialog.h"
#include "editor/scenecommands.h"
#include "editor/settings.h"
#include "editor/theme.h"
#include "editor/weblink.h"
#include "editor/widgets.h"

namespace
{
// the example scenes shipped next to the program (the browser build has them built in)
std::vector<std::filesystem::path> exampleScenes()
{
   std::vector<std::filesystem::path> scenes;
   std::error_code error;
   for (const auto& entry : std::filesystem::directory_iterator(programFolder() / "examples", error))
   {
      if (entry.is_regular_file() && (entry.path().extension() == ".isoform"))
      {
         scenes.push_back(entry.path());
      }
   }
   std::ranges::sort(scenes);
   return scenes;
}

// The menu an extension item belongs to: the part of its path before the first slash.
std::string menuOf(const MenuItemExtension& item)
{
   return item.menu_path.substr(0, item.menu_path.find('/'));
}

std::string labelOf(const MenuItemExtension& item)
{
   const std::size_t slash = item.menu_path.find('/');
   const std::string label = (slash == std::string::npos) ? item.menu_path : item.menu_path.substr(slash + 1);
   return editoricons::label(item.icon.c_str(), label);
}

// Items modules and plugins add to one top-level menu.
void extensionItems(EditorContext& context, const std::string& menu)
{
   if (context.extensions == nullptr)
   {
      return;
   }
   bool first = true;
   for (const MenuItemExtension& item : context.extensions->menuItems())
   {
      if (menuOf(item) != menu)
      {
         continue;
      }
      if (first)
      {
         ImGui::Separator();
         first = false;
      }
      const bool enabled = !item.is_enabled || item.is_enabled(context);
      if (ImGui::MenuItem(labelOf(item).c_str(), item.shortcut.c_str(), false, enabled) && item.run)
      {
         item.run(context);
      }
      if (!item.tooltip.empty())
      {
         widgets::tooltip(item.tooltip.c_str());
      }
   }
}

const char* themeModeIcon(ThemeMode mode)
{
   switch (mode)
   {
      case ThemeMode::Dark:
         return editoricons::theme_dark;
      case ThemeMode::Light:
         return editoricons::theme_light;
      case ThemeMode::FollowSystem:
         return editoricons::theme_follow_system;
   }
   return editoricons::theme_dark;
}

// an accent colour's menu item: its name after a dot in that colour
bool accentItem(AccentColor accent, bool selected)
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::accentColor(accent));
   ImGui::TextUnformatted(editoricons::accent_color);
   ImGui::PopStyleColor();
   ImGui::SameLine();
   return ImGui::MenuItem(std::string(accentColorName(accent)).c_str(), nullptr, selected);
}

// Viewport tools of the modules: those with a button in the toolbar, or the others.
void toolItems(EditorContext& context, bool in_toolbar)
{
   if (context.extensions == nullptr)
   {
      return;
   }
   for (const ViewportToolExtension& tool : context.extensions->viewportTools())
   {
      if (tool.started_by_panel || (tool.show_in_toolbar != in_toolbar))
      {
         continue;
      }
      const std::string label = editoricons::label(tool.icon.c_str(), tool.name);
      const bool active = (context.active_tool == tool.id);
      if (ImGui::MenuItem(label.c_str(), tool.shortcut.c_str(), active))
      {
         context.active_tool = active ? std::string() : tool.id;
      }
      widgets::tooltip(tool.tooltip.c_str());
   }
}
}  // namespace

void commandMenuItem(EditorContext& context, Command command, bool selected, bool enabled)
{
   const CommandInfo& info = commandInfo(command);
   const std::string label = editoricons::label(info.icon, info.label);
   if (ImGui::MenuItem(label.c_str(), info.shortcut, selected, enabled))
   {
      context.commands.post(command);
   }
}

void viewItems(EditorContext& context)
{
   for (const Command command : {Command::ViewPerspective, Command::ViewTop, Command::ViewBottom, Command::ViewFront, Command::ViewLeft})
   {
      commandMenuItem(context, command);
   }
   ImGui::Separator();
   commandMenuItem(context, Command::ZoomExtents);
   commandMenuItem(context, Command::ZoomSelected, false, !context.document.selection().empty());
   if (ImGui::BeginMenu(editoricons::label(editoricons::viewport_layout, "Viewport layout").c_str()))
   {
      ImGui::RadioButton(editoricons::label(editoricons::single_view, "Single view").c_str(), &context.settings.view_count, 1);
      ImGui::RadioButton(editoricons::label(editoricons::two_views, "Two views").c_str(), &context.settings.view_count, 2);
      ImGui::RadioButton(editoricons::label(editoricons::four_views, "Four views").c_str(), &context.settings.view_count, 4);
      ImGui::EndMenu();
   }
}

void moreToolItems(EditorContext& context)
{
   toolItems(context, false);
   extensionItems(context, "Tools");
   ImGui::Separator();
   commandMenuItem(context, Command::ShowRetopology, context.show_retopology);
   widgets::tooltip("Rebuilds the selected part as a clean mesh of quads, for other 3D programs and games");
}

void exportItems(EditorContext& context)
{
   commandMenuItem(context, Command::ExportStl);
   widgets::tooltip("One watertight mesh in millimetres, for the slicer of a 3D printer");
   commandMenuItem(context, Command::PrintLayout);
   widgets::tooltip("Lays the parts out on the printer's plates and writes one file per part");
   extensionItems(context, "Export");
   ImGui::Separator();
   commandMenuItem(context, Command::ExportShadertoy);
   widgets::tooltip("The whole scene as one shader for shadertoy.com, animation included");
}

void MainMenu::createMenu(EditorContext& context)
{
   if (!ImGui::BeginMenu("Create"))
   {
      return;
   }
   std::string category;
   bool open = false;
   for (const NodeType* type : context.library.offered(NodeKind::Primitive))
   {
      const std::string type_category = type->category.empty() ? "Other" : type->category;
      if (type_category != category)
      {
         if (open)
         {
            ImGui::EndMenu();
         }
         category = type_category;
         open = ImGui::BeginMenu(editoricons::label(editoricons::category(category), editoricons::categoryTitle(category)).c_str());
         for (const Assembly* assembly : assemblies::inCategory(type->category))
         {
            if (open && ImGui::MenuItem(editoricons::label(editoricons::primitive(assembly->id), assembly->name).c_str()))
            {
               scenecommands::createAssembly(context.document, context.library, *assembly, context.focus_point());
            }
         }
      }
      if (open && ImGui::MenuItem(editoricons::label(editoricons::primitive(type->id), type->name).c_str()))
      {
         scenecommands::createShape(context.document, context.library, *type, BooleanMode::Union, context.focus_point());
      }
   }
   if (open)
   {
      ImGui::EndMenu();
   }
   ImGui::Separator();
   if (ImGui::MenuItem(editoricons::label(editoricons::group, "Empty group").c_str()))
   {
      scenecommands::createGroup(context.document, context.library);
   }
   ImGui::Separator();
   commandMenuItem(context, Command::AddSky);
   commandMenuItem(context, Command::AddWater);
   ImGui::Separator();
   commandMenuItem(context, Command::ShowCreator);
   ImGui::EndMenu();
}

void MainMenu::appearanceMenu(EditorContext& context)
{
   if (!ImGui::BeginMenu(editoricons::label(editoricons::appearance, "Appearance").c_str()))
   {
      return;
   }
   Appearance& appearance = context.settings.appearance;
   ImGui::SeparatorText("Theme");
   for (const ThemeMode mode : theme_modes)
   {
      const std::string label = editoricons::label(themeModeIcon(mode), themeModeName(mode));
      if (ImGui::MenuItem(label.c_str(), nullptr, appearance.theme == mode))
      {
         appearance.theme = mode;
      }
   }
   widgets::tooltip("Follow system uses the light or dark look your system (or browser) asks for");
   ImGui::SeparatorText("Interface size");
   for (const float scale : interface_scales)
   {
      const std::string percent = std::to_string(std::lround(scale * 100.0f)) + " %";
      if (ImGui::MenuItem(editoricons::label(editoricons::interface_size, percent).c_str(), nullptr, appearance.interface_scale == scale))
      {
         appearance.interface_scale = scale;
      }
   }
   ImGui::SeparatorText("Accent colour");
   for (const AccentColor accent : accent_colors)
   {
      ImGui::PushID(static_cast<int>(accent));
      if (accentItem(accent, appearance.accent == accent))
      {
         appearance.accent = accent;
      }
      ImGui::PopID();
   }
   ImGui::SeparatorText("Icons");
   for (const IconStyle style : icon_styles)
   {
      const std::string label = editoricons::label(editoricons::icon_style, iconStyleName(style));
      if (ImGui::MenuItem(label.c_str(), nullptr, appearance.icons == style))
      {
         appearance.icons = style;
      }
   }
   widgets::tooltip("Plain shows flat icons in one colour");
   ImGui::EndMenu();
}

std::optional<std::filesystem::path> MainMenu::draw(EditorContext& context, bool viewport_maximized)
{
   std::optional<std::filesystem::path> recent_choice;
   if (!ImGui::BeginMainMenuBar())
   {
      return recent_choice;
   }
   const Document& document = context.document;
   const bool has_selection = !document.selection().empty();
   if (ImGui::BeginMenu("File"))
   {
      commandMenuItem(context, Command::NewScene);
      commandMenuItem(context, Command::OpenScene);
      if (filesOutliveSession() &&
          ImGui::BeginMenu(editoricons::label(editoricons::open_recent, "Open recent").c_str(), !context.settings.recent_files.empty()))
      {
         for (const auto& path : context.settings.recent_files)
         {
            if (ImGui::MenuItem(editoricons::label(editoricons::scene_file, pathToUtf8(path)).c_str()))
            {
               recent_choice = path;
            }
         }
         ImGui::EndMenu();
      }
      if (const auto examples = exampleScenes();
          !examples.empty() && ImGui::BeginMenu(editoricons::label(editoricons::open_example, "Open example").c_str()))
      {
         for (const auto& path : examples)
         {
            if (ImGui::MenuItem(editoricons::label(editoricons::scene_file, pathToUtf8(path.stem())).c_str()))
            {
               recent_choice = path;
            }
         }
         ImGui::EndMenu();
      }
      ImGui::Separator();
      commandMenuItem(context, Command::SaveScene);
      commandMenuItem(context, Command::SaveSceneAs);
      ImGui::Separator();
      extensionItems(context, "File");
      ImGui::Separator();
      commandMenuItem(context, Command::Quit);
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Edit"))
   {
      commandMenuItem(context, Command::Undo, false, document.canUndo());
      commandMenuItem(context, Command::Redo, false, document.canRedo());
      ImGui::Separator();
      commandMenuItem(context, Command::Group, false, has_selection);
      commandMenuItem(context, Command::Ungroup, false, has_selection);
      commandMenuItem(context, Command::Duplicate, false, has_selection);
      if (context.user_parts != nullptr)
      {
         commandMenuItem(context, Command::SaveAsPart, false, has_selection);
      }
      commandMenuItem(context, Command::Delete, false, has_selection);
      ImGui::Separator();
      commandMenuItem(context, Command::SelectAll, false, !document.scene().root().children.empty());
      commandMenuItem(context, Command::InvertSelection, false, !document.scene().root().children.empty());
      commandMenuItem(context, Command::SelectNone, false, has_selection);
      extensionItems(context, "Edit");
      ImGui::EndMenu();
   }
   createMenu(context);
   if (ImGui::BeginMenu("Tools"))
   {
      commandMenuItem(context, Command::ToolSelect, context.tool == Tool::Select);
      commandMenuItem(context, Command::ToolMove, context.tool == Tool::Move);
      commandMenuItem(context, Command::ToolRotate, context.tool == Tool::Rotate);
      commandMenuItem(context, Command::ToolScale, context.tool == Tool::Scale);
      ImGui::Separator();
      commandMenuItem(context, Command::ToggleGizmoSpace, context.settings.gizmo_local);
      commandMenuItem(context, Command::ToggleSnap, context.settings.snap_enabled);
      ImGui::Separator();
      toolItems(context, true);
      moreToolItems(context);
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("View"))
   {
      viewItems(context);
      ImGui::Separator();
      commandMenuItem(context, Command::MaximizeViewport, viewport_maximized);
      commandMenuItem(context, Command::ToggleTimeline, context.settings.show_timeline);
      if (ImGui::BeginMenu(editoricons::label(ICON_FA_EYE, "Display").c_str()))
      {
         ImGui::SeparatorText("Shading");
         commandMenuItem(context, Command::ToggleMatcap, context.settings.matcap_display);
         commandMenuItem(context, Command::ToggleSurfaceCheck, context.settings.surface_check_display);
         commandMenuItem(context, Command::ToggleCostView, context.settings.cost_display);
         ImGui::SeparatorText("Show");
         commandMenuItem(context, Command::ToggleGrid, context.settings.show_grid);
         commandMenuItem(context, Command::ToggleCameraGuides, context.settings.show_camera_guides);
         commandMenuItem(context, Command::TogglePrintChecks, context.settings.print_checks);
         ImGui::SeparatorText("Speed");
         commandMenuItem(context, Command::ToggleDraftShading, context.settings.draft_shading);
         commandMenuItem(context, Command::ToggleDraftWhileDragging, context.settings.draft_while_dragging);
         ImGui::EndMenu();
      }
      commandMenuItem(context, Command::ToggleReferences, context.show_references);
      ImGui::Separator();
      if (ImGui::BeginMenu(editoricons::label(editoricons::units, "Units").c_str()))
      {
         for (const DisplayUnit unit : {DisplayUnit::Millimetre, DisplayUnit::Centimetre, DisplayUnit::Metre, DisplayUnit::Inch})
         {
            if (ImGui::MenuItem(
                   editoricons::label(editoricons::units, unitSuffix(unit)).c_str(), nullptr, unit == context.settings.display_unit
                ))
            {
               context.settings.display_unit = unit;
            }
         }
         ImGui::EndMenu();
      }
      appearanceMenu(context);
      ImGui::Separator();
      ImGui::MenuItem(
         editoricons::label(editoricons::collapse_left, "Collapse left panels").c_str(),
         nullptr,
         &context.settings.left_collapsed,
         !viewport_maximized
      );
      ImGui::MenuItem(
         editoricons::label(editoricons::collapse_right, "Collapse right panels").c_str(),
         nullptr,
         &context.settings.right_collapsed,
         !viewport_maximized
      );
      commandMenuItem(context, Command::ResetLayout);
      commandMenuItem(context, Command::ShowLog);
      extensionItems(context, "View");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Export"))
   {
      exportItems(context);
      ImGui::EndMenu();
   }
   if (context.extensions != nullptr)
   {
      // Menus of their own that modules add, such as "Asset", go before Help.
      static const std::set<std::string> built_in{"File", "Edit", "Create", "Tools", "View", "Export", "Help"};
      std::vector<std::string> extra;
      for (const MenuItemExtension& extension : context.extensions->menuItems())
      {
         const std::string menu = menuOf(extension);
         if (!built_in.contains(menu) && (std::ranges::find(extra, menu) == extra.end()))
         {
            extra.push_back(menu);
         }
      }
      for (const std::string& menu : extra)
      {
         if (ImGui::BeginMenu(menu.c_str()))
         {
            extensionItems(context, menu);
            ImGui::EndMenu();
         }
      }
   }
   if (ImGui::BeginMenu("Help"))
   {
      commandMenuItem(context, Command::ShowHowTo);
      commandMenuItem(context, Command::ShowFinder);
      commandMenuItem(context, Command::ShowShortcuts);
      if (ImGui::MenuItem(editoricons::label(editoricons::online_manual, "Online manual").c_str()))
      {
         weblink::open(weblink::manual);
      }
      widgets::tooltip("Opens the manual (the README on GitHub) in your browser");
#ifndef __EMSCRIPTEN__
      if (ImGui::MenuItem(editoricons::label(editoricons::browser_version, "Isoform in the browser").c_str()))
      {
         weblink::open(weblink::browser_version);
      }
      widgets::tooltip("Opens the browser version of Isoform, for trying it or showing it to someone");
#endif
      ImGui::Separator();
      commandMenuItem(context, Command::ShowAbout);
      ImGui::EndMenu();
   }
   ImGui::EndMainMenuBar();
   return recent_choice;
}
