#include "gpu/latestshaderbuild.h"

#include <cmath>
#include <utility>

namespace
{
// how long requests must stop coming before a build starts
constexpr float settle_seconds = 0.25f;
constexpr std::size_t kept_timings = 16;
// an earlier build counts as similar when its code size is within this share of the new one
constexpr float similar_size_share = 0.25f;
}  // namespace

LatestShaderBuild::LatestShaderBuild(Starter starter) : _starter(std::move(starter))
{
}

void LatestShaderBuild::request(const std::string& code)
{
   if (_busy && (code == _code))
   {
      return;
   }
   // the driver cannot stop a build it started, but deleting it lets it drop the result
   _build = ProgramBuild();
   _code = code;
   _busy = true;
   _since = Clock::now();
}

void LatestShaderBuild::cancel()
{
   _build = ProgramBuild();
   _code.clear();
   _busy = false;
}

std::optional<LatestShaderBuild::Result> LatestShaderBuild::poll()
{
   if (!_busy)
   {
      return std::nullopt;
   }
   if (!_build.isStarted())
   {
      if (elapsedSeconds() < settle_seconds)
      {
         return std::nullopt;
      }
      _since = Clock::now();
      _starter(_build, _code);
   }
   if (!_build.isReady())
   {
      return std::nullopt;
   }

   Result result;
   result.code = std::exchange(_code, {});
   _busy = false;
   if (_build.finish(result.program, result.log))
   {
      remember(result.code.size(), elapsedSeconds());
   }
   return result;
}

bool LatestShaderBuild::isBusy() const
{
   return _busy;
}

float LatestShaderBuild::elapsedSeconds() const
{
   return std::chrono::duration<float>(Clock::now() - _since).count();
}

std::optional<float> LatestShaderBuild::expectedSeconds() const
{
   const auto size = static_cast<float>(_code.size());
   std::optional<float> expected;
   auto closest = similar_size_share * size;
   for (const auto& timing : _timings)
   {
      const auto difference = std::abs(static_cast<float>(timing.code_size) - size);
      if (difference <= closest)
      {
         closest = difference;
         expected = timing.seconds;
      }
   }
   return expected;
}

void LatestShaderBuild::remember(std::size_t code_size, float seconds)
{
   if (_timings.size() >= kept_timings)
   {
      _timings.erase(_timings.begin());
   }
   _timings.push_back({code_size, seconds});
}
