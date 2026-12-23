#include "editor/navigationresolution.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
// GPU time a navigating frame may take, so the editor's own drawing still fits a 60 Hz frame
constexpr float budget_milliseconds = 12.0f;
constexpr std::array<float, 5> steps = {0.25f, 0.35f, 0.5f, 0.7f, 1.0f};
constexpr int first_step = 2;           // half resolution until the first measurement
constexpr float step_up_margin = 1.2f;  // the next step up has to fit this many times over
constexpr float smoothing = 0.5f;       // weight of a new measurement against the ones before
}  // namespace

void NavigationResolution::measured(float milliseconds, int pixels)
{
   if ((pixels <= 0) || (milliseconds <= 0.0f))
   {
      return;
   }
   const auto per_pixel = milliseconds / static_cast<float>(pixels);
   _milliseconds_per_pixel = (_milliseconds_per_pixel > 0.0f) ? std::lerp(_milliseconds_per_pixel, per_pixel, smoothing) : per_pixel;
}

float NavigationResolution::choose(int viewport_pixels)
{
   if (_step < 0)
   {
      _step = first_step;
   }
   if ((_milliseconds_per_pixel > 0.0f) && (viewport_pixels > 0))
   {
      // the share of the viewport's pixels that fits the budget, as a scale of each side
      const auto fitting = std::sqrt(budget_milliseconds / (_milliseconds_per_pixel * static_cast<float>(viewport_pixels)));
      while ((_step > 0) && (steps[_step] > fitting))
      {
         --_step;
      }
      if ((_step + 1 < static_cast<int>(steps.size())) && (steps[_step + 1] * step_up_margin <= fitting))
      {
         ++_step;
      }
   }
   return steps[_step];
}
