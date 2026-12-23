#include "gpu/checks/workerchecks.h"

#include <chrono>
#include <future>
#include <string>
#include <thread>

#include "core/shadergenerator.h"
#include "gpu/cellsamplercache.h"
#include "gpu/gl.h"
#include "gpu/latestshaderbuild.h"
#include "gpu/shaderprogram.h"
#include "gpu/volumesampler.h"

namespace gpucheck
{
bool checkBoundsWorker(const CheckContext& context)
{
   const auto& library = context.library;

   CellSamplerCache cache;
   if (!cache.enableWorker())
   {
      return false;
   }
   const auto code = generateSceneCode(Scene(), library, ParameterBinding::Live).code;
   const auto broken = code + "\ninvalid compute shader;\n";
   std::string error;
   // Neither an immediate compiler error nor a ready program should come back from submission.
   if (cache.find(broken, false, error) || !error.empty())
   {
      return false;
   }
   cache.clear();
   if (cache.find(code, false, error) || !error.empty())
   {
      return false;
   }
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      const auto* sampler = cache.find(code, false, error);
      if (!error.empty())
      {
         return false;
      }
      if (cache.find(broken, false, error))
      {
         return false;
      }
      if (sampler && !error.empty())
      {
         return cache.find(code, false, error) == sampler && error.empty();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}

bool checkCancelledWorker(const CheckContext& context)
{
   (void)context;
   // Hold the first request before compilation and undo a replacement before it resumes.
   std::promise<void> entered;
   std::promise<void> resume;
   auto gate = resume.get_future();
   int calls = 0;
   bool skipped = false;
   LatestShaderBuild compiler(
      [&](ProgramBuild& build, const std::string& code)
      {
         if (++calls == 1)
         {
            entered.set_value();
            gate.wait_for(std::chrono::seconds(5));
            build.startCompute({code});
            skipped = !build.isStarted();
            return;
         }
         build.startCompute({code});
      },
      0.0f
   );
   if (!compiler.enableWorker())
   {
      return false;
   }
   const std::string code = "#version 430\nlayout(local_size_x=1) in; void main() {}";
   compiler.request(code);
   compiler.poll();
   if (entered.get_future().wait_for(std::chrono::seconds(5)) != std::future_status::ready)
   {
      resume.set_value();
      return false;
   }
   compiler.request(code + "\n");
   compiler.request(code);
   resume.set_value();
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      if (auto result = compiler.poll())
      {
         return skipped && calls == 2 && result->code == code && result->program.isValid();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}

bool checkWorker(const CheckContext& context)
{
   (void)context;
   const auto caller = std::this_thread::get_id();
   bool on_worker = false;
   LatestShaderBuild compiler(
      [&](ProgramBuild& build, const std::string& code)
      {
         on_worker = std::this_thread::get_id() != caller;
         build.startCompute({code});
      }
   );
   compiler.enableWorker();
   compiler.request(
      "#version 430\nlayout(local_size_x=1) in; uniform int probe; layout(std430,binding=0) buffer B { int value; }; void main() { "
      "value=probe; }"
   );
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      if (auto result = compiler.poll())
      {
         if (!on_worker || !result->program.isValid())
         {
            return false;
         }
         glUseProgram(result->program.id());
         glUseProgram(0);
         return result->program.uniformLocation("probe") >= 0;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}
}  // namespace gpucheck
