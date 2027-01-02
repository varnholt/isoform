#ifndef BOUNDSMEASUREMENT_H
#define BOUNDSMEASUREMENT_H

#include <cstddef>
#include <glm/vec3.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/bounds.h"
#include "core/boundsrefinement.h"
#include "core/shadergenerator.h"
#include "gpu/cellsampler.h"
#include "gpu/cellsamplercache.h"

/// \brief measures the box of one piece of scene code on the GPU, a step at a time, without waiting for the driver.
///
/// Each step() does what is ready: once the program is built it queues the first samples; once the GPU has them,
/// it reads them back and refines, on a worker thread when the level is large, and then queues the next. The object is looked for in
/// growing cubes around the origin until its box keeps clear of the cube's edge; whatever still reaches the largest one (a half space) has
/// no box. An object far from the origin whose modifiers shrink distances is then looked for around its own position.
class BoundsMeasurement
{
public:
   /// \brief takes the code to measure, the buffers to sample with and where the object stands.
   BoundsMeasurement(GeneratedScene code, CellBuffers buffers, const glm::vec3& position = glm::vec3(0.0f));
   BoundsMeasurement(BoundsMeasurement&& other) noexcept = default;
   BoundsMeasurement& operator=(BoundsMeasurement&& other) noexcept = default;

   /// \brief takes the next step if it is ready.
   /// \param wait waits for the driver and the GPU instead of returning when they are busy
   /// \return true once the measurement is done
   bool step(CellSamplerCache& programs, bool wait);

   /// \brief takes the next step like step(), but queues a level only while sample_budget is not used up, and takes
   /// the level's samples from it. One level may overdraw it.
   bool step(CellSamplerCache& programs, bool wait, std::size_t& sample_budget);

   /// \brief returns true once the box is found, or known to be missing.
   bool isDone() const;

   /// \brief returns the box once done; nothing for an empty object, a half space or code that does not build.
   const std::optional<Bounds>& result() const;

   /// \brief returns the compiler log when the code does not build.
   const std::string& error() const;

   /// \brief hands the buffers back for the next measurement.
   CellBuffers takeBuffers();

private:
   struct Feed;

   void startSearch();
   void feedLevel();
   void finishLevel();
   Bounds currentCube() const;
   bool aroundObject() const;  //!< the search has moved on to the cubes around the object's own position

   GeneratedScene _code;
   CellBuffers _buffers;
   glm::vec3 _position;                          //!< the object's own origin
   bool _sampling = false;                       //!< a level is queued on the GPU
   std::size_t _search = 0;                      //!< index of the search cube
   std::optional<BoundsRefinement> _refinement;  //!< empty while a worker refines
   std::shared_ptr<Feed> _feed;                  //!< the worker's refinement, shared so a dropped one can finish
   std::optional<Bounds> _surely_inside;         //!< holds every point that read as inside, over all searches
   std::optional<Bounds> _result;
   std::string _error;
   bool _parameters_uploaded = false;
   bool _done = false;
};

#endif  // BOUNDSMEASUREMENT_H
