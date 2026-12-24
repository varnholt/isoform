#pragma once

#include <atomic>
#include <memory>
#include <utility>

/// \brief read side of a StopSource: long work checks stopRequested() and returns early.
///
/// A portable stand-in for std::stop_token: Apple's standard library does not offer it yet. A default token is never
/// stopped.
class StopToken
{
public:
   StopToken() = default;

   bool stopRequested() const
   {
      return _flag && _flag->load(std::memory_order_relaxed);
   }

private:
   friend class StopSource;
   explicit StopToken(std::shared_ptr<const std::atomic<bool>> flag) : _flag(std::move(flag))
   {
   }

   std::shared_ptr<const std::atomic<bool>> _flag;
};

/// \brief asks work running elsewhere to stop; the work holds a token() taken before it started.
///
/// A portable stand-in for std::stop_source. Each source has its own flag, so assigning a new source starts afresh
/// and leaves tokens of the old one stopped or running as they were.
class StopSource
{
public:
   void requestStop()
   {
      _flag->store(true, std::memory_order_relaxed);
   }

   bool stopRequested() const
   {
      return _flag->load(std::memory_order_relaxed);
   }

   StopToken token() const
   {
      return StopToken(_flag);
   }

private:
   std::shared_ptr<std::atomic<bool>> _flag = std::make_shared<std::atomic<bool>>(false);
};
