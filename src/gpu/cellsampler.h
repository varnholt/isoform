#ifndef CELLSAMPLER_H
#define CELLSAMPLER_H

#include <cstddef>
#include <string>
#include <vector>

#include "core/boundsrefinement.h"
#include "gpu/programbuild.h"
#include "gpu/shaderprogram.h"

/// \brief the GPU buffers one bounds measurement samples with: the scene's parameters, the cells of a refinement
/// level and the distances read at their children. Buffers only grow. Movable, not copyable; needs a GL context.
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

   /// \brief copies the distances of the last level to the CPU. Waits for the GPU unless it already finished.
   void readDistances(std::size_t count, std::vector<float>& distances) const;

private:
   friend class CellSampler;

   void release();

   unsigned int _parameters = 0;
   unsigned int _cells = 0;
   unsigned int _distances = 0;
   std::size_t _cell_capacity = 0;      //!< cells the cell buffer holds
   std::size_t _distance_capacity = 0;  //!< floats the distance buffer holds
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
};

#endif  // CELLSAMPLER_H
