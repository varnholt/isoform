#include "editor/surfacechecklegend.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/heatramp.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float margin = 8.0f;
constexpr float panel_width = 280.0f;
constexpr float smallest_square_mm = 0.1f;
constexpr float largest_square_mm = 1000.0f;
// the colours shaders/viewport.glsl draws seams, start dots and surfaces without coordinates in
constexpr ImVec4 seam_color{1.0f, 0.85f, 0.1f, 1.0f};
constexpr ImVec4 start_color{0.1f, 0.85f, 0.3f, 1.0f};
constexpr ImVec4 none_color{0.3f, 0.3f, 0.3f, 1.0f};

void swatch(const ImVec4& color, const char* text)
{
   const float side = ImGui::GetTextLineHeight();
   const ImVec2 corner = ImGui::GetCursorScreenPos();
   ImGui::GetWindowDrawList()->AddRectFilled(corner, {corner.x + side, corner.y + side}, ImGui::GetColorU32(color));
   ImGui::Dummy({side, side});
   ImGui::SameLine();
   ImGui::TextUnformatted(text);
}

void drawStretchRamp()
{
   const float width = ImGui::GetContentRegionAvail().x;
   // squeezed is blue (0), even the middle, stretched red (1), as shaders/viewport.glsl tints the squares
   heatramp::drawBar(0.0f, 1.0f);
   const char* middle = "even";
   const char* right = "stretched";
   ImGui::TextDisabled("squeezed");
   ImGui::SameLine((width - ImGui::CalcTextSize(middle).x) * 0.5f + ImGui::GetStyle().WindowPadding.x);
   ImGui::TextDisabled("%s", middle);
   ImGui::SameLine(width - ImGui::CalcTextSize(right).x + ImGui::GetStyle().WindowPadding.x);
   ImGui::TextDisabled("%s", right);
}

void drawSquareSize(Settings& settings, float square_mm)
{
   bool automatic = settings.surface_check_mm <= 0.0f;
   if (ImGui::Checkbox("Auto", &automatic))
   {
      settings.surface_check_mm = automatic ? 0.0f : square_mm;
   }
   widgets::tooltip("Pick a square size that suits the size of the scene");
   ImGui::SameLine();
   ImGui::BeginDisabled(automatic);
   float shown = square_mm;
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
   if (widgets::lengthValue("##square", &shown, 1, settings.display_unit, smallest_square_mm, largest_square_mm))
   {
      settings.surface_check_mm = shown;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Side of a checker square, measured on the pattern");
}
}  // namespace

namespace surfacechecklegend
{
void draw(EditorContext& context, float square_mm, const glm::vec2& origin, const glm::vec2& size)
{
   Settings& settings = context.settings;
   if (!settings.surface_check_display)
   {
      return;
   }
   const float gap = theme::px(margin);
   ImGui::SetNextWindowPos({origin.x + size.x - gap, origin.y + size.y - gap}, ImGuiCond_Always, {1.0f, 1.0f});
   ImGui::SetNextWindowSize({theme::px(panel_width), 0.0f});
   ImGui::SetNextWindowBgAlpha(0.85f);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
   if (ImGui::Begin("##surface_check", nullptr, flags))
   {
      ImGui::TextUnformatted(ICON_FA_CHESS_BOARD "  Surface checker");
      ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
      if (ImGui::SmallButton(ICON_FA_XMARK))
      {
         settings.surface_check_display = false;
      }
      widgets::tooltip("Turn the checker off (also View > Surface checker)");
      ImGui::TextDisabled("Squares as patterns and textures lie on the surface");
      drawStretchRamp();
      ImGui::Spacing();
      swatch(seam_color, "Seam: where the pattern is cut");
      swatch(start_color, "Where a part's rows start");
      swatch(none_color, "Shape without surface coordinates");
      ImGui::Spacing();
      drawSquareSize(settings, square_mm);
   }
   ImGui::End();
}
}  // namespace surfacechecklegend
