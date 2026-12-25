#ifndef SCENEBOUNDS_H
#define SCENEBOUNDS_H

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <vector>

#include "core/bounds.h"
#include "core/scene.h"
#include "gpu/boundsmeasurement.h"
#include "gpu/cellsampler.h"
#include "gpu/cellsamplercache.h"
#include "gpu/measuredboxcache.h"

/// \brief keeps a measured world-space box for every object of the scene, so rendering can skip far-away objects
/// and zoom-to-everything, STL export and drag creation know real sizes.
///
/// Boxes are measured on the GPU from each object's own code (generateObjectCode). An object whose code or values
/// changed since its last measurement has no box until it is measured again, so a stale box never clips it.
/// Measuring never waits for the driver or the GPU: several objects are measured at once, each a step per frame,
/// and a measurement whose object changed meanwhile is dropped, so only the newest state ever gets a box.
/// Needs a current GL context with the functions loaded (loadGlFunctions); destroy it before the context.
class SceneBounds
{
public:
   /// Prepare the interactive compiler after GL initialization, before the first frame.
   void enableBackgroundBuilds();

   /// \brief keeps measured boxes in this file and takes boxes from it instead of measuring the same code again (see
   /// MeasuredBoxCache); needs a current GL context. Without it every object is measured.
   void keepBoxesIn(const std::filesystem::path& file);

   /// \brief takes the next measuring steps that are ready, for the objects that changed. Cheap when nothing changed;
   /// call once per frame.
   /// \param time_budget_ms starts no more work after this long and continues next frame
   void update(const Scene& scene, const NodeLibrary& library, float time_budget_ms);

   /// \brief measures every object that changed and waits until all are done, e.g. for the command line.
   void measureAll(const Scene& scene, const NodeLibrary& library);

   /// \brief returns the boxes of all objects that have an up-to-date measurement, plus those of groups that could
   /// not be measured as a whole but whose added members all could.
   const ObjectBoundsMap& objectBounds() const;

   /// \brief returns the boxes that still hold for this scene: objectBounds() without those of objects that changed
   /// since their measurement, or whose members did. Use it right after an edit, before the next update() has
   /// noticed it.
   ObjectBoundsMap currentBounds(const Scene& scene, const NodeLibrary& library) const;

   /// \brief returns the box of one object, if measured.
   std::optional<Bounds> boundsOf(int id) const;

   /// \brief returns the box around all visible objects, once every visible object is measured. When the scene as a
   /// whole cannot be measured, it is built from its members' boxes, where cutting members never make it bigger.
   std::optional<Bounds> sceneBounds() const;

   /// \brief returns true when every visible object has been measured since its last change.
   bool isComplete() const;

   /// \brief how far measuring has come, as of the last update()
   struct Progress
   {
      int measured = 0;  //!< visible objects and groups with an up-to-date measurement
      int total = 0;     //!< visible objects and groups to measure
   };

   /// \brief returns how many of the visible objects are measured, e.g. to show while an opened scene waits for them.
   Progress progress() const;

   /// \brief forgets every measurement, e.g. after loading another scene.
   void clear();

private:
   /// \brief one object being measured, in the state its signature describes
   struct Job
   {
      int id = 0;
      std::size_t signature = 0;
      std::optional<std::uint64_t> kept_key;  //!< where the box is kept once measured, see MeasuredBoxCache
      BoundsMeasurement measurement;
   };

   void advance(const Scene& scene, const NodeLibrary& library, float time_budget_ms, bool wait);
   void stepJobs(bool wait, std::chrono::steady_clock::time_point start, float time_budget_ms, std::size_t& sample_budget);
   CellBuffers spareBuffers();

   CellSamplerCache _programs;
   MeasuredBoxCache _kept_boxes;
   std::deque<Job> _jobs;                             //!< measurements under way, polled in turn
   std::vector<CellBuffers> _spare_buffers;           //!< buffers of finished measurements, for the next ones
   ObjectBoundsMap _bounds;                           //!< measured boxes
   ObjectBoundsMap _all;                              //!< measured boxes plus those of groups built from their members' boxes
   std::unordered_map<int, std::size_t> _signatures;  //!< hash of an object's code and values when it was measured
   std::optional<Bounds> _scene_bounds;
   bool _complete = false;
   Progress _progress;
};

#endif  // SCENEBOUNDS_H
