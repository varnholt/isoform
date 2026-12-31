#include "editor/printcheckpanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float margin = 8.0f;
constexpr float panel_width = 280.0f;
constexpr float swatch_size = 12.0f;
constexpr float min_wall_limit_mm = 0.05f;
constexpr float max_wall_limit_mm = 20.0f;
constexpr float min_overhang_degrees = 0.0f;
constexpr float max_overhang_degrees = 89.0f;
// shaders/printcheck.glsl mixes these into the surface colour
constexpr ImVec4 overhang_color{1.0f, 0.18f, 0.08f, 1.0f};
constexpr ImVec4 thin_color{0.15f, 0.45f, 1.0f, 1.0f};

void swatch(const ImVec4& color)
{
   const float size = theme::px(swatch_size);
   const ImVec2 corner = ImGui::GetCursorScreenPos();
   const float lift = 0.5f * (ImGui::GetTextLineHeight() - size);
   ImGui::GetWindowDrawList()->AddRectFilled(
      {corner.x, corner.y + lift}, {corner.x + size, corner.y + lift + size}, ImGui::GetColorU32(color)
   );
   ImGui::Dummy({size, ImGui::GetTextLineHeight()});
   ImGui::SameLine();
}
}  // namespace

namespace printcheckpanel
{
void draw(EditorContext& context, const glm::vec2& origin, const glm::vec2& size)
{
   Settings& settings = context.settings;
   if (!settings.print_checks)
   {
      return;
   }
   const float gap = theme::px(margin);
   ImGui::SetNextWindowPos({origin.x + gap, origin.y + size.y - gap}, ImGuiCond_Always, {0.0f, 1.0f});
   ImGui::SetNextWindowSize({theme::px(panel_width), 0.0f});
   ImGui::SetNextWindowBgAlpha(0.85f);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
   if (ImGui::Begin("##print_checks", nullptr, flags))
   {
      ImGui::TextUnformatted(ICON_FA_TRIANGLE_EXCLAMATION "  Print checks");
      ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
      if (ImGui::SmallButton(ICON_FA_XMARK))
      {
         settings.print_checks = false;
      }
      widgets::tooltip("Turn the print checks off (also View > Display > Print checks)");

      // both value fields start where the longer label ends, so they line up
      const char* overhang_label = "Overhang steeper than";
      const float field_x =
         ImGui::GetCursorPosX() + theme::px(swatch_size) + ImGui::GetStyle().ItemSpacing.x * 2.0f + ImGui::CalcTextSize(overhang_label).x;
      swatch(overhang_color);
      ImGui::TextUnformatted(overhang_label);
      ImGui::SameLine(field_x);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
      widgets::NumberSpec angle;
      angle.format = "%.0f\xc2\xb0";
      angle.speed = 0.5f;
      angle.step = 5.0f;
      angle.min_value = min_overhang_degrees;
      angle.max_value = max_overhang_degrees;
      widgets::numberValue("##overhang", &settings.print_overhang_degrees, 1, angle);
      widgets::tooltip(
         "Surfaces facing down more steeply than this, measured from the vertical (a wall is 0, a ceiling 90), need "
         "support unless they rest on the build plate (the model's lowest point). 45 suits most printers."
      );

      swatch(thin_color);
      ImGui::TextUnformatted("Wall thinner than");
      ImGui::SameLine(field_x);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
      widgets::lengthValue("##min_wall", &settings.print_min_wall_mm, 1, settings.display_unit, min_wall_limit_mm, max_wall_limit_mm);
      widgets::tooltip(
         "Walls thinner than this may not print or break: about two nozzle widths, e.g. 0.8 mm for a 0.4 mm nozzle.\n"
         "Measured straight into the model from each surface point."
      );
   }
   ImGui::End();
}
}  // namespace printcheckpanel
