#include "editor/buildoverlay.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

#include "editor/theme.h"

namespace
{
// a build shorter than this is over before the box would be noticed, so it does not flash up
constexpr float show_after_seconds = 0.4f;
constexpr float dim_alpha = 0.35f;
constexpr float box_width = 240.0f;
constexpr float box_padding = 10.0f;
constexpr float box_rounding = 6.0f;
constexpr float box_alpha = 0.92f;
constexpr float bar_height = 4.0f;
constexpr float bar_gap = 8.0f;
constexpr float track_alpha = 0.6f;
// the sweeping bar: a segment of this share of the track, one sweep every period
constexpr float sweep_share = 0.3f;
constexpr float sweep_period_seconds = 1.6f;
// an estimate that runs out holds the bar here instead of reaching the end
constexpr float estimate_cap = 0.95f;
constexpr auto handover_text = "Finishing the shader...";
constexpr auto handover_detail = "The graphics driver needs a few seconds";
constexpr auto first_start_text = "Preparing shaders for your graphics card...";
constexpr auto first_start_note = "Only on the first start";
}  // namespace

namespace
{
/// \brief dims the view and draws the box: a line of text, a dim detail on a line of its own below it (left out when
/// empty) and a bar. The bar fills to fraction when there is one, and sweeps otherwise.
void drawBox(
   const char* text,
   const char* detail,
   std::optional<float> fraction,
   float seconds,
   const glm::vec2& origin,
   const glm::vec2& size
)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(
      {origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, theme::color(theme::colors().app_background, dim_alpha)
   );

   const float padding = theme::px(box_padding);
   const bool has_detail = (detail != nullptr) && (detail[0] != '\0');
   // the box grows with the text, so a larger text size still fits
   const float text_width = std::max(ImGui::CalcTextSize(text).x, has_detail ? ImGui::CalcTextSize(detail).x : 0.0f);
   const float width = std::min(std::max(theme::px(box_width), text_width + 2.0f * padding), size.x - 2.0f * padding);
   const float line = ImGui::GetTextLineHeight();
   const float text_height = has_detail ? (line + ImGui::GetTextLineHeightWithSpacing()) : line;
   const float height = padding * 2.0f + text_height + theme::px(bar_gap) + theme::px(bar_height);
   const ImVec2 box_min{origin.x + (size.x - width) * 0.5f, origin.y + (size.y - height) * 0.5f};
   const ImVec2 box_max{box_min.x + width, box_min.y + height};
   draw->AddRectFilled(box_min, box_max, theme::color(theme::colors().raised_background, box_alpha), theme::px(box_rounding));
   draw->AddRect(box_min, box_max, theme::color(theme::colors().border, 1.0f), theme::px(box_rounding));

   const ImVec2 text_position{box_min.x + padding, box_min.y + padding};
   draw->AddText(text_position, ImGui::GetColorU32(theme::colors().text), text);
   if (has_detail)
   {
      draw->AddText(
         {text_position.x, text_position.y + ImGui::GetTextLineHeightWithSpacing()}, ImGui::GetColorU32(theme::colors().text_dim), detail
      );
   }

   const ImVec2 track_min{box_min.x + padding, text_position.y + text_height + theme::px(bar_gap)};
   const ImVec2 track_max{box_max.x - padding, track_min.y + theme::px(bar_height)};
   const float track_width = track_max.x - track_min.x;
   const float rounding = theme::px(bar_height) * 0.5f;
   draw->AddRectFilled(track_min, track_max, theme::color(theme::colors().field_background, track_alpha), rounding);

   float from = 0.0f;
   float to = 0.0f;
   if (fraction.has_value())
   {
      to = std::clamp(*fraction, 0.0f, 1.0f);
   }
   else
   {
      // a segment sliding in from the left and out at the right, clipped to the track
      const float phase = std::fmod(seconds, sweep_period_seconds) / sweep_period_seconds;
      from = std::clamp(phase * (1.0f + sweep_share) - sweep_share, 0.0f, 1.0f);
      to = std::clamp(phase * (1.0f + sweep_share), 0.0f, 1.0f);
   }
   draw->AddRectFilled(
      {track_min.x + from * track_width, track_min.y},
      {track_min.x + to * track_width, track_max.y},
      ImGui::GetColorU32(theme::colors().accent),
      rounding
   );
}
}  // namespace

void buildoverlay::draw(const SceneBuildProgress& progress, bool first_start, const glm::vec2& origin, const glm::vec2& size)
{
   if (!progress.building || (progress.seconds < show_after_seconds))
   {
      return;
   }
   if (progress.showing_draft)
   {
      // the draft is a usable view: only a quiet note at the bottom, nothing over the model
      char note[96];
      if (progress.handing_over)
      {
         std::snprintf(note, sizeof(note), "%s", handover_text);
      }
      else
      {
         std::snprintf(note, sizeof(note), "Draft view, full shader compiling...  %d s", static_cast<int>(progress.seconds));
      }
      const float padding = theme::px(box_padding);
      ImGui::GetWindowDrawList()->AddText(
         {origin.x + padding, origin.y + size.y - padding - ImGui::GetTextLineHeight()}, ImGui::GetColorU32(theme::colors().text_dim), note
      );
      return;
   }
   if (progress.handing_over)
   {
      // the next frame waits for the driver: this picture stays up meanwhile, so it says why nothing moves
      drawBox(handover_text, handover_detail, 1.0f, progress.seconds, origin, size);
      return;
   }
   char text[96];
   std::snprintf(
      text, sizeof(text), "%s  %d s", first_start ? first_start_text : "Compiling shaders...", static_cast<int>(progress.seconds)
   );
   char detail[96];
   std::optional<float> fraction;
   if (first_start)
   {
      // step 2 of 2 after measuring: there is no earlier build to estimate from on a first start
      std::snprintf(detail, sizeof(detail), "%s: building the view", first_start_note);
   }
   else if (progress.expected_seconds.has_value())
   {
      std::snprintf(detail, sizeof(detail), "about %d s", static_cast<int>(std::ceil(*progress.expected_seconds)));
      if (*progress.expected_seconds > 0.0f)
      {
         fraction = std::min(progress.seconds / *progress.expected_seconds, estimate_cap);
      }
   }
   else
   {
      std::snprintf(detail, sizeof(detail), "%s", progress.showing_previous ? "showing the last version" : "");
   }
   drawBox(text, detail, fraction, progress.seconds, origin, size);
}

void buildoverlay::drawMeasuring(int measured, int total, float seconds, bool first_start, const glm::vec2& origin, const glm::vec2& size)
{
   if ((total <= 0) || (seconds < show_after_seconds))
   {
      return;
   }
   char text[96];
   std::snprintf(text, sizeof(text), "%s  %d s", first_start ? first_start_text : "Measuring objects...", static_cast<int>(seconds));
   char detail[96];
   if (first_start)
   {
      std::snprintf(detail, sizeof(detail), "%s: measuring objects, %d of %d", first_start_note, measured, total);
   }
   else
   {
      std::snprintf(detail, sizeof(detail), "%d of %d", measured, total);
   }
   drawBox(text, detail, static_cast<float>(measured) / static_cast<float>(total), seconds, origin, size);
}
