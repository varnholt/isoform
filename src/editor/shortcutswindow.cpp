#include "editor/shortcutswindow.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/commands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float default_width = 560.0f;
constexpr float default_height = 640.0f;

struct Binding
{
   const char* keys;
   const char* action;
};

const Binding mouse_bindings[] = {
   {"Left click", "Select (clicking a child selects that child)"},
   {"Ctrl+left click", "Add to or remove from the selection"},
   {"Alt+middle drag", "Orbit around the selection or the middle of the model"},
   {"Middle drag or Shift+left drag", "Pan (or drag the round handle under the view cube)"},
   {"Two-finger scroll sideways, Shift+wheel", "Pan"},
   {"Middle double-click", "Zoom Extents: frame the whole model"},
   {"Wheel", "Zoom toward the cursor"},
   {"Alt+right drag", "Zoom"},
   {"Right click", "Viewport menu"},
   {"Alt+click a shape button", "Create as Subtract"},
   {"Ctrl+click a shape button", "Create as Intersect"},
};

const Binding key_bindings[] = {
   {"Arrows", "Move tool: nudge 1 mm in the view plane (Shift 10 mm, Ctrl 0.1 mm)"},
   {"Page Up / Page Down", "Move tool: nudge along the view direction"},
   {"Arrows", "Rotate tool: turn 15\xc2\xb0 (Shift 45\xc2\xb0, Ctrl 1\xc2\xb0)"},
   {"Up / Down", "Scale tool: scale by 10 %"},
   {"Ctrl while dragging the gizmo", "Snap on or off for this drag"},
   {"F2 / double-click", "Rename in the Scene list"},
};

// The action first and the keys after it, as in the menus.
void setupColumns()
{
   ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthStretch);
   ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthFixed);
}

void table(const char* id, const auto& rows)
{
   if (ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
   {
      setupColumns();
      for (const Binding& row : rows)
      {
         ImGui::TableNextRow();
         ImGui::TableNextColumn();
         ImGui::TextWrapped("%s", row.action);
         ImGui::TableNextColumn();
         ImGui::TextColored(theme::colors().accent_hovered, "%s", row.keys);
      }
      ImGui::EndTable();
   }
}
}  // namespace

void ShortcutsWindow::show()
{
   _open = true;
}

void ShortcutsWindow::draw()
{
   if (!_open)
   {
      return;
   }
   widgets::placeDialog(default_width, default_height);
   if (ImGui::Begin(ICON_FA_KEYBOARD "  Keyboard Shortcuts", &_open))
   {
      ImGui::SeparatorText("Commands");
      if (ImGui::BeginTable("##commands", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
      {
         setupColumns();
         for (const CommandInfo& info : allCommands())
         {
            if (info.shortcut[0] == 0)
            {
               continue;
            }
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s %s", info.icon, info.label);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::colors().accent_hovered, "%s", info.shortcut);
         }
         ImGui::EndTable();
      }
      ImGui::SeparatorText("Mouse");
      table("##mouse", mouse_bindings);
      ImGui::SeparatorText("Keys");
      table("##keys", key_bindings);
   }
   ImGui::End();
}
