#include "editor/heatramp.h"

#include <algorithm>
#include <cmath>

#include "editor/theme.h"

namespace
{
constexpr float bar_height = 10.0f;
constexpr int bar_steps = 32;
}  // namespace

namespace heatramp
{
ImVec4 color(float x)
{
   const auto channel = [x](float centre) { return std::clamp(1.5f - std::abs((4.0f * x) - centre), 0.0f, 1.0f); };
   return {channel(3.0f), channel(2.0f), channel(1.0f), 1.0f};
}

void drawBar(float left, float right)
{
   const float width = ImGui::GetContentRegionAvail().x;
   const float height = theme::px(bar_height);
   const ImVec2 corner = ImGui::GetCursorScreenPos();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float step = width / static_cast<float>(bar_steps);
   for (int i = 0; i < bar_steps; ++i)
   {
      const float from = left + ((right - left) * static_cast<float>(i) / bar_steps);
      const float to = left + ((right - left) * static_cast<float>(i + 1) / bar_steps);
      const ImU32 start = ImGui::GetColorU32(color(from));
      const ImU32 end = ImGui::GetColorU32(color(to));
      const ImVec2 min{corner.x + (step * static_cast<float>(i)), corner.y};
      draw->AddRectFilledMultiColor(min, {min.x + step + 1.0f, corner.y + height}, start, end, end, start);
   }
   ImGui::Dummy({width, height});
}
}  // namespace heatramp
