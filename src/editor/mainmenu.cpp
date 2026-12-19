#include "editor/mainmenu.h"

#include <imgui.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "editor/filedialog.h"

namespace
{
// The menu an extension item belongs to: the part of its path before the first slash.
std::string menuOf(const MenuItemExtension& item)
{
   return item.menu_path.substr(0, item.menu_path.find('/'));
}

std::string labelOf(const MenuItemExtension& item)
{
   const std::size_t slash = item.menu_path.find('/');
   const std::string label = (slash == std::string::npos) ? item.menu_path : item.menu_path.substr(slash + 1);
   return (item.icon.empty() ? std::string("    ") : item.icon) + "  " + label;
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

// Viewport tools of the modules, listed with the transform tools.
void toolItems(EditorContext& context)
{
   if ((context.extensions == nullptr) || context.extensions->viewportTools().empty())
   {
      return;
   }
   ImGui::Separator();
   for (const ViewportToolExtension& tool : context.extensions->viewportTools())
   {
      const std::string label = tool.icon + "  " + tool.name;
      const bool active = (context.active_tool == tool.id);
      if (ImGui::MenuItem(label.c_str(), tool.shortcut.c_str(), active))
      {
         context.active_tool = active ? std::string() : tool.id;
      }
      widgets::tooltip(tool.tooltip.c_str());
   }
}
}  // namespace

void MainMenu::item(EditorContext& context, Command command, bool selected, bool enabled)
{
   const CommandInfo& info = commandInfo(command);
   const std::string label = (info.icon[0] != 0) ? (std::string(info.icon) + "  " + info.label) : std::string("      ") + info.label;
   if (ImGui::MenuItem(label.c_str(), info.shortcut, selected, enabled))
   {
      context.commands.post(command);
   }
}

void MainMenu::createMenu(EditorContext& context)
{
   if (!ImGui::BeginMenu("Create"))
   {
      return;
   }
   std::string category;
   bool open = false;
   for (const NodeType* type : context.library.ofKind(NodeKind::Primitive))
   {
      const std::string type_category = type->category.empty() ? "Other" : type->category;
      if (type_category != category)
      {
         if (open)
         {
            ImGui::EndMenu();
         }
         category = type_category;
         open = ImGui::BeginMenu(category.c_str());
      }
      if (open && ImGui::MenuItem(type->name.c_str()))
      {
         scenecommands::createShape(context.document, context.library, *type, BooleanMode::Union, context.focus_point());
      }
   }
   if (open)
   {
      ImGui::EndMenu();
   }
   ImGui::Separator();
   if (ImGui::MenuItem("Empty Group"))
   {
      scenecommands::createGroup(context.document, context.library);
   }
   if (ImGui::MenuItem("Reference Image Plane..."))
   {
      if (const auto path = askForFileToOpen(FileKind::Image))
      {
         std::string error;
         if (scenecommands::createReferenceImage(context.document, context.library, *path, context.focus_point(), error) == 0)
         {
            context.log.add(LogWindow::Level::Error, "Reference image: " + error);
         }
      }
   }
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
      item(context, Command::NewScene);
      item(context, Command::OpenScene);
      if (ImGui::BeginMenu("      Open Recent", !context.settings.recent_files.empty()))
      {
         for (const auto& path : context.settings.recent_files)
         {
            const std::u8string text = path.u8string();
            if (ImGui::MenuItem(reinterpret_cast<const char*>(text.c_str())))
            {
               recent_choice = path;
            }
         }
         ImGui::EndMenu();
      }
      ImGui::Separator();
      item(context, Command::SaveScene);
      item(context, Command::SaveSceneAs);
      ImGui::Separator();
      extensionItems(context, "File");
      ImGui::Separator();
      item(context, Command::Quit);
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Edit"))
   {
      item(context, Command::Undo, false, document.canUndo());
      item(context, Command::Redo, false, document.canRedo());
      ImGui::Separator();
      item(context, Command::Group, false, has_selection);
      item(context, Command::Ungroup, false, has_selection);
      item(context, Command::Duplicate, false, has_selection);
      item(context, Command::Delete, false, has_selection);
      ImGui::Separator();
      item(context, Command::SelectNone, false, has_selection);
      extensionItems(context, "Edit");
      ImGui::EndMenu();
   }
   createMenu(context);
   if (ImGui::BeginMenu("Tools"))
   {
      item(context, Command::ToolSelect, context.tool == Tool::Select);
      item(context, Command::ToolMove, context.tool == Tool::Move);
      item(context, Command::ToolRotate, context.tool == Tool::Rotate);
      item(context, Command::ToolScale, context.tool == Tool::Scale);
      ImGui::Separator();
      item(context, Command::ToggleGizmoSpace, context.settings.gizmo_local);
      item(context, Command::ToggleSnap, context.settings.snap_enabled);
      toolItems(context);
      extensionItems(context, "Tools");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("View"))
   {
      item(context, Command::ViewPerspective);
      item(context, Command::ViewTop);
      item(context, Command::ViewBottom);
      item(context, Command::ViewFront);
      item(context, Command::ViewLeft);
      ImGui::Separator();
      item(context, Command::ZoomExtents);
      item(context, Command::ZoomSelected);
      if (ImGui::BeginMenu("      Viewport layout"))
      {
         for (int count : {1, 2, 4})
         {
            ImGui::RadioButton(count == 1 ? "Single view" : count == 2 ? "Two views" : "Four views", &context.settings.view_count, count);
         }
         ImGui::EndMenu();
      }
      item(context, Command::MaximizeViewport, viewport_maximized);
      item(context, Command::ToggleGrid, context.settings.show_grid);
      item(context, Command::ToggleDraftShading, context.settings.draft_shading);
      item(context, Command::ToggleDraftWhileDragging, context.settings.draft_while_dragging);
      ImGui::Separator();
      if (ImGui::BeginMenu("      Units"))
      {
         for (const DisplayUnit unit : {DisplayUnit::Millimetre, DisplayUnit::Centimetre, DisplayUnit::Metre, DisplayUnit::Inch})
         {
            if (ImGui::MenuItem(unitSuffix(unit), nullptr, unit == context.settings.display_unit))
            {
               context.settings.display_unit = unit;
            }
         }
         ImGui::EndMenu();
      }
      item(context, Command::ShowLog);
      ImGui::MenuItem("      Collapse left panels", nullptr, &context.settings.left_collapsed, !viewport_maximized);
      ImGui::MenuItem("      Collapse right panels", nullptr, &context.settings.right_collapsed, !viewport_maximized);
      item(context, Command::ResetLayout);
      extensionItems(context, "View");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Export"))
   {
      item(context, Command::ExportShadertoy);
      item(context, Command::ExportStl);
      extensionItems(context, "Export");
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
      item(context, Command::ShowShortcuts);
      ImGui::EndMenu();
   }
   ImGui::EndMainMenuBar();
   return recent_choice;
}
