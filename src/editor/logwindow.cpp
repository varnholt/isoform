#include "editor/logwindow.h"

#include <cstdio>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/theme.h"

namespace
{
constexpr float default_width = 620.0f;
constexpr float default_height = 300.0f;
}  // namespace

void LogWindow::add(Level level, const std::string& message)
{
   _entries.push_back({level, message});
#ifdef __EMSCRIPTEN__
   // also in the browser's console, where page problems are looked for
   std::fprintf((level == Level::Error) ? stderr : stdout, "%s\n", message.c_str());
#endif
   if (level == Level::Error)
   {
      ++_error_count;
      _open = true;
   }
}

void LogWindow::show()
{
   _open = true;
}

int LogWindow::errorCount() const
{
   return _error_count;
}

void LogWindow::draw()
{
   if (!_open)
   {
      return;
   }
   ImGui::SetNextWindowSize({theme::px(default_width), theme::px(default_height)}, ImGuiCond_FirstUseEver);
   if (ImGui::Begin(ICON_FA_LIST "  Log", &_open))
   {
      if (ImGui::Button(ICON_FA_TRASH_CAN "  Clear"))
      {
         _entries.clear();
         _error_count = 0;
      }
      ImGui::SameLine();
      if (ImGui::Button(ICON_FA_COPY "  Copy all"))
      {
         std::string all;
         for (const auto& entry : _entries)
         {
            all += entry.message + "\n";
         }
         ImGui::SetClipboardText(all.c_str());
      }
      ImGui::Separator();
      ImGui::BeginChild("##entries");
      if (_entries.empty())
      {
         ImGui::TextDisabled("No messages.");
      }
      for (const auto& entry : _entries)
      {
         const bool is_error = (entry.level == Level::Error);
         ImGui::PushStyleColor(ImGuiCol_Text, is_error ? theme::colors().danger : theme::colors().text_dim);
         ImGui::TextUnformatted(is_error ? ICON_FA_TRIANGLE_EXCLAMATION : ICON_FA_CIRCLE_INFO);
         ImGui::PopStyleColor();
         ImGui::SameLine();
         ImGui::TextWrapped("%s", entry.message.c_str());
      }
      ImGui::EndChild();
   }
   ImGui::End();
}
