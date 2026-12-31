#include "editor/aboutwindow.h"

#include <IconsFontAwesome6.h>

#include <cstddef>
#include <string>

#include "editor/theme.h"
#include "editor/uitexture.h"
#include "editor/weblink.h"
#include "editor/widgets.h"
#include "gpu/gl.h"

extern const unsigned char appIconPicture[];
extern const std::size_t appIconPicture_size;

namespace
{
constexpr float icon_side = 88.0f;
constexpr float text_width = 420.0f;

std::string glText(GLenum name)
{
   const GLubyte* text = glGetString(name);
   return (text != nullptr) ? reinterpret_cast<const char*>(text) : "unknown";
}

void linkButton(const char* label, const char* address)
{
   if (ImGui::Button(label))
   {
      weblink::open(address);
   }
   widgets::tooltip(address);
}
}  // namespace

void AboutWindow::show()
{
   _open = true;
}

void AboutWindow::draw()
{
   if (!_open)
   {
      return;
   }
   if (_icon == 0)
   {
      _icon = uitexture::fromPicture(std::string(reinterpret_cast<const char*>(appIconPicture), appIconPicture_size));
   }
   ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse;
   if (ImGui::Begin(ICON_FA_CIRCLE_INFO "  About Isoform", &_open, flags))
   {
      const float side = theme::px(icon_side);
      ImGui::Image(_icon, {side, side});
      ImGui::SameLine(0, theme::px(16.0f));
      ImGui::BeginGroup();
      ImGui::PushFont(theme::titleFont());
      ImGui::TextUnformatted("Isoform");
      ImGui::PopFont();
      ImGui::TextUnformatted("Version " APP_VERSION);
      ImGui::TextDisabled("A 3D modeler that builds with formulas instead of meshes.");
      ImGui::TextDisabled("(c) 2026 Matthias Varnholt. Free under the MIT licence.");
      ImGui::EndGroup();
      ImGui::Spacing();
      linkButton(ICON_FA_BOOK "  Manual", weblink::manual);
      ImGui::SameLine();
      linkButton(ICON_FA_CODE "  Source code", weblink::project);
      ImGui::SameLine();
      linkButton(ICON_FA_DOWNLOAD "  Downloads", weblink::downloads);

      ImGui::SeparatorText("This computer");
      const std::string card = glText(GL_RENDERER);
      const std::string driver = glText(GL_VERSION);
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + theme::px(text_width));
      ImGui::Text("Graphics card: %s", card.c_str());
      ImGui::Text("Driver: OpenGL %s", driver.c_str());
      if (ImGui::Button(ICON_FA_COPY "  Copy for a bug report"))
      {
         ImGui::SetClipboardText(("Isoform " APP_VERSION "\nGraphics card: " + card + "\nDriver: OpenGL " + driver + "\n").c_str());
      }
      ImGui::SeparatorText("Built with");
      ImGui::TextDisabled(
         "Dear ImGui, ImGuizmo, ImGuiColorTextEdit, GLFW, GLM, JSON for Modern C++, stb, Eigen, xatlas and Instant Meshes. "
         "Fonts: Inter, JetBrains Mono and Font Awesome."
      );
      ImGui::PopTextWrapPos();
      if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape))
      {
         _open = false;
      }
   }
   ImGui::End();
}
