#ifndef BOUNDSMEASUREMENT_H
#define BOUNDSMEASUREMENT_H

#include <cstddef>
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
/// no box.
///
/// When helper processes run (see MeasuringProcesses), a measurement that does not wait goes to one of them instead,
/// so the editor never builds its program; code reading sculpt volumes is measured here, since only this process
/// holds their textures.
class BoundsMeasurement
{
public:
   /// \brief takes the code to measure and the buffers to sample with.
   BoundsMeasurement(GeneratedScene code, CellBuffers buffers);
   ~BoundsMeasurement();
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
   struct Elsewhere;

   /// \brief starts or polls the measurement in a helper process.
   /// \return true while it is there, false once it is done or measuring falls back to this process
   bool stepElsewhere(bool wait);

   void startSearch();
   void feedLevel();
   void finishLevel();

   GeneratedScene _code;
   CellBuffers _buffers;
   bool _sampling = false;                       //!< a level is queued on the GPU
   std::size_t _search = 0;                      //!< index of the search cube
   std::optional<BoundsRefinement> _refinement;  //!< empty while a worker refines
   std::shared_ptr<Feed> _feed;                  //!< the worker's refinement, shared so a dropped one can finish
   std::shared_ptr<Elsewhere> _elsewhere;        //!< the measurement in a helper process, shared with its thread
   bool _here = false;                           //!< measured in this process
   std::optional<Bounds> _result;
   std::string _error;
   bool _parameters_uploaded = false;
   bool _done = false;
};

#endif  // BOUNDSMEASUREMENT_H
