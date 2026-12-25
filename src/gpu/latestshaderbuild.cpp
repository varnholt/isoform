#include "gpu/latestshaderbuild.h"
#include "gpu/frametimings.h"

#include <GLFW/glfw3.h>
#include <cmath>
#include <thread>
#include <utility>
#include "gpu/gpufence.h"

namespace
{
constexpr std::size_t kept_timings = 16;
// an earlier build counts as similar when its code size is within this share of the new one
constexpr float similar_size_share = 0.25f;
// a native build that took longer than this ran the driver's full compiler, which then also takes a while to hand the
// program over; a build from the driver's cache is ready within a frame or two and is handed over at once
constexpr float announced_handover_after_seconds = 0.5f;

LatestShaderBuild::Result runWorker(GLFWwindow* window, LatestShaderBuild::Starter start, std::string code, StopToken stop)
{
   LatestShaderBuild::Result result;
   result.code = code;
   glfwMakeContextCurrent(window);
   if (glfwGetCurrentContext() != window)
   {
      result.log = "Could not activate shader compiler context";
      return result;
   }
   // Drop abandoned GL objects before releasing the worker context. A driver
   // call already in progress cannot be interrupted, but no later stage need run.
   if (!stop.stopRequested())
   {
      ProgramBuild build(stop);
      start(build, code);
      if (!stop.stopRequested() && build.finish(result.program, result.log))
      {
         GpuFence fence;
         fence.place();
         while (!stop.stopRequested() && !fence.reached(false))
         {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
         }
         if (stop.stopRequested())
         {
            result.program = ShaderProgram();
         }
      }
   }
   glfwMakeContextCurrent(nullptr);
   return result;
}
}  // namespace

LatestShaderBuild::LatestShaderBuild(Starter starter, float settle_seconds) : _starter(std::move(starter)), _settle_seconds(settle_seconds)
{
}

bool LatestShaderBuild::enableWorker()
{
#ifdef __EMSCRIPTEN__
   // a WebGL context belongs to the page and shares nothing with other contexts: shaders build where they are used
   return false;
#endif
   if (_worker || !glfwGetCurrentContext())
   {
      return _worker != nullptr;
   }
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   _worker = glfwCreateWindow(1, 1, "Shader compiler", nullptr, glfwGetCurrentContext());
   glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
   return _worker != nullptr;
}

void LatestShaderBuild::setSettleSeconds(float seconds)
{
   _settle_seconds = seconds;
}

LatestShaderBuild::~LatestShaderBuild()
{
   // GLFW requires the context to have been released before the window is destroyed.
   if (_result.valid())
   {
      _stop.requestStop();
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
   _stop.requestStop();
   _build = ProgramBuild();
   _code = code;
   _busy = true;
   _handing_over = false;
   _since = Clock::now();
}

void LatestShaderBuild::cancel()
{
   _stop.requestStop();
   _build = ProgramBuild();
   _code.clear();
   _busy = false;
   _handing_over = false;
}

bool LatestShaderBuild::hasWorker() const
{
   return _worker != nullptr;
}

std::optional<LatestShaderBuild::Result> LatestShaderBuild::poll()
{
   if (!_busy)
   {
      return std::nullopt;
   }
   return hasWorker() ? pollWorker() : pollNative();
}

std::optional<LatestShaderBuild::Result> LatestShaderBuild::pollWorker()
{
   if (_result.valid())
   {
      if (_result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
      {
         return std::nullopt;
      }
      auto result = _result.get();
      // A build that ran to the end for the code wanted now is used, even when an edit and its undo
      // asked to stop it on the way: the same code gives the same program. Cancelled builds come back empty.
      if ((result.code != _code) || (_stop.stopRequested() && !result.program.isValid()))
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
   if (elapsedSeconds() >= _settle_seconds)
   {
      _since = Clock::now();
      _stop = StopSource();
      _result = std::async(std::launch::async, runWorker, _worker, _starter, _code, _stop.token());
   }
   return std::nullopt;
}

std::optional<LatestShaderBuild::Result> LatestShaderBuild::pollNative()
{
   if (!_build.isStarted())
   {
      if (elapsedSeconds() < _settle_seconds)
      {
         return std::nullopt;
      }
      _since = Clock::now();
      FrameTimer timer(FrameStage::Start);
      _starter(_build, _code);
   }
   bool ready;
   {
      FrameTimer timer(FrameStage::Ready);
      ready = _build.isReady();
   }
   if (!ready)
   {
      return std::nullopt;
   }
   // one more frame, so the editor can show why it is about to stop for a moment
   if (!_handing_over && (elapsedSeconds() > announced_handover_after_seconds))
   {
      _handing_over = true;
      return std::nullopt;
   }

   Result result;
   result.code = std::exchange(_code, {});
   _busy = false;
   FrameTimer timer(FrameStage::Finish);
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

bool LatestShaderBuild::isHandingOver() const
{
   return _busy && _handing_over;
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
