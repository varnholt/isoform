#ifndef PROGRAMBUILD_H
#define PROGRAMBUILD_H

#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "core/stopflag.h"
#include "gpu/programbinarycache.h"

class ShaderProgram;

/// \brief one GL program on its way from source to linked program.
///
/// When the driver offers parallel shader compile (hasParallelShaderCompile), starting returns at once and the driver
/// builds on its own threads; isReady() then tells, without waiting, whether finish() would wait. Without it,
/// finish() simply waits. Dropping an unfinished build discards it. Movable, not copyable.
class ProgramBuild
{
public:
   ProgramBuild() = default;
   explicit ProgramBuild(StopToken stop);
   ~ProgramBuild();
   ProgramBuild(const ProgramBuild&) = delete;
   ProgramBuild& operator=(const ProgramBuild&) = delete;
   ProgramBuild(ProgramBuild&& other) noexcept;
   ProgramBuild& operator=(ProgramBuild&& other) noexcept;

   /// \brief starts compiling and linking a vertex and a fragment shader, each given as source parts. Discards an
   /// earlier build. The parts may go away once this returns.
   void startGraphics(const std::vector<std::string_view>& vertex, const std::vector<std::string_view>& fragment);

   /// \brief starts compiling and linking a compute shader from source parts. Discards an earlier build.
   /// On the OpenGL 4.1 path, which has no compute shaders, the same source is built as a vertex shader whose outputs
   /// named in feedback are captured (see glportable::capturePoints); without them the build reports that it needs
   /// OpenGL 4.3.
   void startCompute(const std::vector<std::string_view>& compute, const std::vector<const char*>& feedback = {});

   /// \brief returns true between a start and finish().
   bool isStarted() const;

   /// \brief returns true when finish() would not wait for the driver; always true without parallel shader compile.
   bool isReady() const;

   /// \brief waits for the build if needed and hands the linked program over; the build is empty afterwards.
   /// \return false with the compiler or linker log; the program is then left empty
   bool finish(ShaderProgram& program, std::string& log);

private:
   struct Stage
   {
      unsigned int type = 0;
      unsigned int shader = 0;
   };

   void addStage(unsigned int type, const std::vector<std::string_view>& parts);
   void link(const std::vector<const char*>& feedback = {});
   void applyBindings();
   bool loadKept();
   void release();

   std::vector<Stage> _stages;
   unsigned int _program = 0;
   StopToken _stop;
   // the OpenGL 4.1 path's texture units and uniform block bindings, set once the program is linked
   std::vector<std::pair<std::string, int>> _sampler_units;
   std::vector<std::pair<std::string, int>> _block_bindings;
   bool _compute_unsupported = false;   //!< a compute build asked for on OpenGL 4.1
   programbinarycache::Key _cache_key;  //!< where the linked program is kept; empty when it came from there
};

#endif  // PROGRAMBUILD_H
