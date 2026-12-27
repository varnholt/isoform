#include "editor/costlegend.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "editor/heatramp.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float margin = 8.0f;
constexpr float panel_width = 260.0f;
constexpr std::size_t parts_listed = 5;
// shaders/viewport.glsl colours scene evaluations on a log scale that reaches red at 2^12
constexpr float ramp_top_exponent = 12.0f;

void drawRamp()
{
   const float width = ImGui::GetContentRegionAvail().x;
   heatramp::drawBar(0.0f, 1.0f);
   const auto evaluations_at = [](float x) { return static_cast<int>(std::exp2(x * ramp_top_exponent)); };
   char middle[16];
   char top[16];
   std::snprintf(middle, sizeof(middle), "%d", evaluations_at(0.5f));
   std::snprintf(top, sizeof(top), "%d+", evaluations_at(1.0f));
   ImGui::TextDisabled("1");
   ImGui::SameLine((width - ImGui::CalcTextSize(middle).x) * 0.5f + ImGui::GetStyle().WindowPadding.x);
   ImGui::TextDisabled("%s", middle);
   ImGui::SameLine(width - ImGui::CalcTextSize(top).x + ImGui::GetStyle().WindowPadding.x);
   ImGui::TextDisabled("%s", top);
}

void drawParts(const std::vector<PartCost>& parts)
{
   if (parts.empty())
   {
      ImGui::TextDisabled("Measuring the parts...");
      return;
   }
   // without a clock on the graphics card (macOS, browsers) only the number of computations is known
   const bool timed = std::ranges::any_of(parts, [](const PartCost& part) { return part.time_share > 0.0f; });
   ImGui::TextUnformatted(timed ? "Most graphics card time" : "Most computations");
   widgets::tooltip(
      timed ? "Share of the time the graphics card spent computing parts in this view, measured on every 4th pixel"
            : "Share of the part computations in this view, counted on every 4th pixel"
   );
   const float column = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("100 %").x;
   for (std::size_t i = 0; i < std::min(parts.size(), parts_listed); ++i)
   {
      const PartCost& part = parts[i];
      const float share = timed ? part.time_share : part.share;
      widgets::fittedText(part.name.empty() ? std::string("(unnamed)") : part.name);
      ImGui::SameLine(column + ImGui::GetStyle().WindowPadding.x);
      ImGui::Text("%3.0f %%", 100.0f * share);
   }
}
}  // namespace

namespace costlegend
{
void draw(EditorContext& context, const std::vector<PartCost>& parts, const glm::vec2& origin, const glm::vec2& size)
{
   Settings& settings = context.settings;
   if (!settings.cost_display)
   {
      return;
   }
   const float gap = theme::px(margin);
   ImGui::SetNextWindowPos({origin.x + size.x - gap, origin.y + size.y - gap}, ImGuiCond_Always, {1.0f, 1.0f});
   ImGui::SetNextWindowSize({theme::px(panel_width), 0.0f});
   ImGui::SetNextWindowBgAlpha(0.85f);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
   if (ImGui::Begin("##render_cost", nullptr, flags))
   {
      ImGui::TextUnformatted(ICON_FA_FIRE "  Render cost");
      ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
      if (ImGui::SmallButton(ICON_FA_XMARK))
      {
         settings.cost_display = false;
      }
      widgets::tooltip("Turn the heat map off (also View > Render cost heat map)");
      ImGui::TextDisabled("Scene evaluations per pixel");
      drawRamp();
      ImGui::Spacing();
      drawParts(parts);
   }
   ImGui::End();
}
}  // namespace costlegend
