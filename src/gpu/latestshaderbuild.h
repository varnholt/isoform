#ifndef LATESTSHADERBUILD_H
#define LATESTSHADERBUILD_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <optional>
#include <string>
#include <vector>
#include "core/stopflag.h"

#include "gpu/programbuild.h"
#include "gpu/shaderprogram.h"

struct GLFWwindow;

/// \brief builds the newest of a stream of shader code versions in the background, without waiting for the driver.
///
/// A request waits until requests stop coming for a moment (an edit followed by freshly measured object boxes changes
/// the code several times in a row), and a newer request discards a build that is still running, so only the newest
/// code is ever built. Remembers how long builds took, to estimate the next one of a similar size.
class LatestShaderBuild
{
public:
   /// \brief starts building the given code.
   using Starter = std::function<void(ProgramBuild& build, const std::string& code)>;

   /// \brief what a finished build produced.
   struct Result
   {
      std::string code;
      ShaderProgram program;  //!< empty when the build failed
      std::string log;        //!< the compiler or linker log of a failed build
   };

   explicit LatestShaderBuild(Starter starter, float settle_seconds = 0.25f);
   ~LatestShaderBuild();
   bool enableWorker();

   /// \brief sets how long requests must stop changing before a build starts; 0 builds at once.
   void setSettleSeconds(float seconds);

   /// \brief asks for this code to be built; replaces any earlier request and discards its build.
   void request(const std::string& code);

   /// \brief drops the request and its build, e.g. when the code in use is wanted again.
   void cancel();

   /// \brief starts the build once requests have settled and returns its result once the driver is done.
   /// Call every frame; it never waits for the driver while parallel shader compile is available.
   std::optional<Result> poll();

   /// \brief returns true from a request until its result is returned.
   bool isBusy() const;

   /// \brief returns true for the frame before a long build is handed over. NVIDIA reports a program complete and
   /// still finishes it in the call that hands it over, for about as long again as the build took, and nothing else in
   /// the process can draw meanwhile. This frame is the last one drawn before that wait, so it can say why.
   bool isHandingOver() const;

   /// \brief returns the seconds since the request, or since the build started.
   float elapsedSeconds() const;

   /// \brief returns how long the build should take, when an earlier one of a similar size was timed.
   std::optional<float> expectedSeconds() const;

private:
   using Clock = std::chrono::steady_clock;

   struct Timing
   {
      std::size_t code_size = 0;
      float seconds = 0.0f;
   };

   void remember(std::size_t code_size, float seconds);
   /// \brief returns true when builds run on the worker context instead of the calling one.
   bool hasWorker() const;
   /// \brief polls a build on the worker context; also starts one once requests have settled.
   std::optional<Result> pollWorker();
   /// \brief polls a build on the calling context; also starts one once requests have settled.
   std::optional<Result> pollNative();

   Starter _starter;
   float _settle_seconds;
   ProgramBuild _build;
   GLFWwindow* _worker = nullptr;
   std::future<Result> _result;
   StopSource _stop;
   std::string _code;
   bool _busy = false;
   bool _handing_over = false;    //!< the build is complete and is handed over in the next poll
   Clock::time_point _since;      //!< time of the request, then of the build start
   std::vector<Timing> _timings;  //!< recent successful builds, oldest first
};

#endif  // LATESTSHADERBUILD_H
