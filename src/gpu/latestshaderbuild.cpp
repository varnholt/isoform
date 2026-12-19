#include "gpu/latestshaderbuild.h"
#include "gpu/frametimings.h"

#include <GLFW/glfw3.h>
#include <cmath>
#include <utility>
#include "gpu/gpufence.h"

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

void LatestShaderBuild::enableWorker()
{
   if (_worker || !glfwGetCurrentContext())
   {
      return;
   }
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   _worker = glfwCreateWindow(1, 1, "Shader compiler", nullptr, glfwGetCurrentContext());
   glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
}

LatestShaderBuild::~LatestShaderBuild()
{
   // GLFW requires the context to have been released before the window is destroyed.
   if (_result.valid())
   {
      _result.wait();
   }
   if (_worker)
   {
      glfwDestroyWindow(_worker);
   }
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
   if (_worker)
   {
      if (_result.valid())
      {
         if (_result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
         {
            return std::nullopt;
         }
         auto result = _result.get();
         if (result.code != _code)
         {
            return std::nullopt;
         }
         _busy = false;
         if (result.program.isValid())
         {
            remember(result.code.size(), elapsedSeconds());
         }
         _code.clear();
         return result;
      }
      if (elapsedSeconds() >= settle_seconds)
      {
         _since = Clock::now();
         _result = std::async(
            std::launch::async,
            [window = _worker, start = _starter, code = _code]
            {
               Result result;
               result.code = code;
               glfwMakeContextCurrent(window);
               if (glfwGetCurrentContext() != window)
               {
                  result.log = "Could not activate shader compiler context";
                  return result;
               }
               ProgramBuild build;
               start(build, code);
               if (build.finish(result.program, result.log))
               {
                  GpuFence fence;
                  fence.place();
                  while (!fence.reached(true))
                  {
                  }
               }
               glfwMakeContextCurrent(nullptr);
               return result;
            }
         );
      }
      return std::nullopt;
   }
   if (!_build.isStarted())
   {
      if (elapsedSeconds() < settle_seconds)
      {
         return std::nullopt;
      }
      _since = Clock::now();
      FrameTimer timer(&FrameTimings::start);
      _starter(_build, _code);
   }
   bool ready;
   {
      FrameTimer timer(&FrameTimings::ready);
      ready = _build.isReady();
   }
   if (!ready)
   {
      return std::nullopt;
   }

   Result result;
   result.code = std::exchange(_code, {});
   _busy = false;
   FrameTimer timer(&FrameTimings::finish);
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
