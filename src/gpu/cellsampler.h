#ifndef CELLSAMPLER_H
#define CELLSAMPLER_H

#include <chrono>
#include <cstddef>
#include <glm/vec4.hpp>
#include <string>
#include <vector>

#include "core/boundsrefinement.h"
#include "gpu/programbuild.h"
#include "gpu/shaderprogram.h"

/// \brief the GPU buffers one bounds measurement samples with: the scene's parameters, the cells of a refinement
/// level and the distances read at their children. Buffers only grow. Movable, not copyable; needs a GL context.
///
/// Cells and distances live in memory this process writes and reads directly, and after a level's distances the GPU
/// writes a finish number there too. So queueing a level, finding out whether it is done and reading it ask the driver
/// nothing: while the viewport keeps the driver busy, every question to it waits until the queued frames are drawn,
/// often hundreds of milliseconds (#137).
struct GLsyncObject;

class CellBuffers
{
public:
   CellBuffers();
   ~CellBuffers();
   CellBuffers(const CellBuffers&) = delete;
   CellBuffers& operator=(const CellBuffers&) = delete;
   CellBuffers(CellBuffers&& other) noexcept;
   CellBuffers& operator=(CellBuffers&& other) noexcept;

   /// \brief uploads the scene parameters the sampled code reads.
   void setParameters(const std::vector<float>& parameters);

   /// \brief returns true once the GPU wrote all distances of the last level.
   /// \param wait waits for the GPU instead of returning false
   bool isFinished(bool wait);

   /// \brief copies the distances of the last level to the CPU. Waits for the GPU unless it already finished.
   void readDistances(std::size_t count, std::vector<float>& distances);

private:
   friend class CellSampler;
   using Clock = std::chrono::steady_clock;

   /// \brief writes a level's cells and makes room for its distances; the last level must have been read.
   void queueLevel(const std::vector<BoundsRefinement::Cell>& cells, std::size_t samples);
   /// \brief returns the number the GPU is to write after this level's distances.
   int markFinish();
   void release();

   unsigned int _parameters = 0;
   unsigned int _cells = 0;
   unsigned int _distances = 0;
   unsigned int _finish = 0;
   glm::vec4* _cell_data = nullptr;        //!< the cell buffer, mapped for writing
   const float* _distance_data = nullptr;  //!< the distance buffer, mapped for reading
   const int* _finish_data = nullptr;      //!< the finish number, mapped for reading
   int _finish_mark = 0;                   //!< the finish number of the last level
   bool _queued = false;                   //!< the last level may still be sampled
   Clock::time_point _queued_at;           //!< when the last level was queued
   GLsyncObject* _fence = nullptr;         //!< OpenGL 4.1: signalled once the last level's distances are written
   std::size_t _cell_capacity = 0;         //!< cells the cell buffer holds
   std::size_t _distance_capacity = 0;     //!< floats the distance buffer holds
};
/// \brief the compute program that reads a scene's distance at the children of a refinement level's cells.
class CellSampler
{
public:
   /// \brief starts building the program for some scene code (map() with its parameter buffer).
   static void startBuild(ProgramBuild& build, const std::string& scene_code);

   /// \brief takes the program of a finished build.
   /// \return false with the compiler or linker log
   bool take(ProgramBuild& build, std::string& log);
   void take(ShaderProgram program);

   /// \brief returns true once a build was taken successfully.
   bool isValid() const;

   /// \brief uploads the level's cells and queues the samples of their children, in BoundsRefinement::feed() order;
   /// the distances can be read once the GPU is done.
   void dispatch(const BoundsRefinement& refinement, CellBuffers& buffers) const;

private:
   ShaderProgram _program;
   int _first_sample = -1;
   int _sample_count = -1;
   int _split = -1;
   int _finish = -1;
};

#endif  // CELLSAMPLER_H
