#ifndef FRAMETIMINGS_H
#define FRAMETIMINGS_H

#include <chrono>
#include <optional>

// CPU wall times on the snapshot thread. Worker compilation never contributes.
struct FrameTimings
{
   double start = 0;
   double ready = 0;
   double finish = 0;
   double draw = 0;
   double bounds = 0;
   double swap = 0;
   double pick = 0;
};

inline thread_local std::optional<FrameTimings> frame_timings;

class FrameTimer
{
public:
   explicit FrameTimer(double FrameTimings::*field) : _field(field)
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
         (*frame_timings).*_field += std::chrono::duration<double, std::milli>(Clock::now() - _start).count();
      }
   }

private:
   using Clock = std::chrono::steady_clock;
   double FrameTimings::*_field;
   Clock::time_point _start;
};

#endif
