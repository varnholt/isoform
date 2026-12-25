#ifndef BACKGROUNDJOB_H
#define BACKGROUNDJOB_H

#include <chrono>
#include <future>
#include <optional>
#include <utility>

#include "core/stopflag.h"

/// \brief one piece of work on a worker thread that the interface checks once per frame: start it, ask it to stop,
/// and take its result once it is done, without waiting for it.
///
/// The work gets a StopToken; work that can stop early checks it and returns. Destroying a running job waits for the
/// work to end, so ask it to stop first.
template <typename Result>
class BackgroundJob
{
public:
   /// \brief starts work(StopToken) -> Result on a worker thread with a fresh stop flag; the job must not be running.
   template <typename Work>
   void start(Work work)
   {
      _stop = StopSource{};
      _result = std::async(std::launch::async, [work = std::move(work), token = _stop.token()]() mutable { return work(token); });
   }

   /// \brief returns true from start until the result has been taken.
   bool isRunning() const
   {
      return _result.valid();
   }

   /// \brief asks the running work to stop; its result still arrives and can be taken (or ignored).
   void requestStop()
   {
      _stop.requestStop();
   }

   /// \brief returns true when a stop was asked for since the last start.
   bool stopRequested() const
   {
      return _stop.stopRequested();
   }

   /// \brief returns the result once the work is done, once; nullopt while it runs or when nothing was started.
   std::optional<Result> takeResult()
   {
      if (!_result.valid() || (_result.wait_for(std::chrono::seconds(0)) != std::future_status::ready))
      {
         return std::nullopt;
      }
      return _result.get();
   }

private:
   StopSource _stop;
   std::future<Result> _result;
};

#endif  // BACKGROUNDJOB_H
