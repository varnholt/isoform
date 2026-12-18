#include "editor/mainmenu.h"

#include <imgui.h>

#include <string>

#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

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
      item(context, Command::MaximizeViewport, viewport_maximized);
      item(context, Command::ToggleGrid, context.settings.show_grid);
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
      item(context, Command::ResetLayout);
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Export"))
   {
      item(context, Command::ExportShadertoy);
      item(context, Command::ExportStl);
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Help"))
   {
      item(context, Command::ShowShortcuts);
      ImGui::EndMenu();
   }
   ImGui::EndMainMenuBar();
   return recent_choice;
}
