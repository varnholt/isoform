#ifndef FRAMETIMINGS_H
#define FRAMETIMINGS_H

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>

// CPU wall times on the snapshot thread. Worker compilation never contributes.
enum class FrameStage : std::size_t
{
   Start,
   Ready,
   Finish,
   Draw,
   Bounds,
   Swap,
   Pick,
   LinkStatus,
   EditorWait,
   UiWait,
   PresentWait,
   Count
};

using FrameTimings = std::array<double, std::to_underlying(FrameStage::Count)>;
inline thread_local std::optional<FrameTimings> frame_timings;

class FrameTimer
{
public:
   explicit FrameTimer(FrameStage stage) : _stage(stage)
   {
      if (frame_timings)
      {
         _start = Clock::now();
      }
   }
   ~FrameTimer()
   {
      if (frame_timings)
      {
         frame_timings->at(std::to_underlying(_stage)) += std::chrono::duration<double, std::milli>(Clock::now() - _start).count();
      }
   }

private:
   using Clock = std::chrono::steady_clock;
   FrameStage _stage;
   Clock::time_point _start;
};

#endif
