#include "editor/statusbar.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/theme.h"

namespace
{
const char* toolName(Tool tool)
{
   switch (tool)
   {
      case Tool::Select:
         return ICON_FA_ARROW_POINTER " Select";
      case Tool::Move:
         return ICON_FA_UP_DOWN_LEFT_RIGHT " Move";
      case Tool::Rotate:
         return ICON_FA_ROTATE " Rotate";
      case Tool::Scale:
         return ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER " Scale";
   }
   return "";
}

// What the cursor keys do with the current tool, so the step sizes are never a secret.
const char* keyHelp(Tool tool)
{
   switch (tool)
   {
      case Tool::Select:
      case Tool::Move:
         return "Arrows/PgUp/PgDn: move 1 mm (Shift 10 mm, Ctrl 0.1 mm)";
      case Tool::Rotate:
         return "Arrows/PgUp/PgDn: turn 15\xc2\xb0 (Shift 45\xc2\xb0, Ctrl 1\xc2\xb0)";
      case Tool::Scale:
         return "Up/Down: scale by 10 %";
   }
   return "";
}

void separator()
{
   ImGui::SameLine();
   ImGui::TextColored(theme::colors().text_faint, "|");
   ImGui::SameLine();
}
}  // namespace

float StatusBar::height()
{
   return ImGui::GetFrameHeight();
}

void StatusBar::draw(const EditorContext& context, const std::string& message)
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + viewport->WorkSize.y - height()});
   ImGui::SetNextWindowSize({viewport->WorkSize.x, height()});
   ImGui::SetNextWindowViewport(viewport->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                  ImGuiWindowFlags_NoFocusOnAppearing;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ImGui::GetStyle().FramePadding.x * 2.0f, ImGui::GetStyle().FramePadding.y});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().app_background);
   ImGui::Begin("##status", nullptr, flags);

   // a viewport tool (Measure, Sculpt, ...) owns the mouse and keys while it is active, so it names itself instead
   const ViewportToolExtension* viewport_tool =
      ((context.extensions != nullptr) && !context.active_tool.empty()) ? context.extensions->findTool(context.active_tool) : nullptr;
   if (viewport_tool != nullptr)
   {
      ImGui::TextColored(theme::colors().accent_hovered, "%s %s", viewport_tool->icon.c_str(), viewport_tool->name.c_str());
   }
   else
   {
      ImGui::TextColored(theme::colors().accent_hovered, "%s", toolName(context.tool));
   }
   separator();
   const auto& selection = context.document.selection();
   const SceneObject* primary = context.document.scene().find(context.document.primary());
   if (primary == nullptr)
   {
      ImGui::TextColored(theme::colors().text_dim, "Nothing selected");
   }
   else if (selection.size() == 1)
   {
      ImGui::Text("%s", primary->name.c_str());
   }
   else
   {
      ImGui::Text("%d objects (last: %s)", static_cast<int>(selection.size()), primary->name.c_str());
   }
   if (viewport_tool == nullptr)
   {
      separator();
      ImGui::TextColored(theme::colors().text_dim, "%s", keyHelp(context.tool));
   }
   if (!context.hint.empty())
   {
      separator();
      ImGui::TextColored(theme::colors().text_dim, "%s", context.hint.c_str());
   }
   if (!message.empty())
   {
      const float width = ImGui::CalcTextSize(message.c_str()).x;
      ImGui::SameLine(ImGui::GetWindowWidth() - width - ImGui::GetStyle().WindowPadding.x);
      ImGui::TextColored(theme::colors().warning, "%s", message.c_str());
   }
   ImGui::End();
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
}
