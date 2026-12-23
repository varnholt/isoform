#ifndef GPUTIMER_H
#define GPUTIMER_H

#include <array>
#include <optional>

/// \brief measures how long the GPU takes for the commands between begin() and end(), without waiting for it: a
/// measurement can be read a few frames later. Needs a current OpenGL context; owns its GL queries.
class GpuTimer
{
public:
   GpuTimer() = default;
   ~GpuTimer();
   GpuTimer(const GpuTimer&) = delete;
   GpuTimer& operator=(const GpuTimer&) = delete;

   /// \brief starts a measurement and returns true; returns false and skips it while every query still waits for the GPU.
   bool begin();

   /// \brief ends the measurement begin() started.
   void end();

   /// \brief returns the milliseconds of the oldest measurement the GPU has finished, once; no value while none has.
   std::optional<float> poll();

private:
   static constexpr int query_count = 4;  //!< measurements in flight; the GPU runs a frame or two behind
   std::array<unsigned int, query_count> _queries{};
   std::array<bool, query_count> _pending{};
   int _next = 0;  //!< the query begin() uses
   int _oldest = 0;
   bool _running = false;
};

#endif  // GPUTIMER_H
