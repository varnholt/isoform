#include "gpu/boundsmeasurement.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <glm/vector_relational.hpp>
#include <limits>
#include <thread>
#include <utility>

#include "gpu/measuringprocesses.h"
#include "gpu/volumetextures.h"

namespace
{
// objects are looked for in cubes around the origin of these half sizes, in this order, until the box found keeps clear
// of the cube's edge; whatever still reaches it (a half space) keeps no box. The first cube is large, so far-apart
// parts (array copies) are all found. The smaller ones come next for fields that a modifier like Twist shrinks far
// away: their cells are fine enough to see past that halo, where the large cube takes the halo for surface.
constexpr std::array<float, 7> search_half_extents_mm{1000.0f, 64.0f, 256.0f, 4000.0f, 16000.0f, 64000.0f, 256000.0f};
// a box closer to the search edge than this share of the search size may be cut off by it
constexpr float search_edge_fraction = 1.0f / 64.0f;
// levels with more samples than this are refined on a worker thread: millions of them take the CPU tens of ms
constexpr std::size_t max_samples_on_caller = std::size_t{1} << 16;

Bounds searchCube(std::size_t index)
{
   const auto half_extent = search_half_extents_mm[index];
   return {glm::vec3(-half_extent), glm::vec3(half_extent)};
}

bool nearEdge(const Bounds& box, const Bounds& search)
{
   const auto edge = search_edge_fraction * (search.max.x - search.min.x);
   return glm::any(glm::lessThan(box.min, search.min + edge)) || glm::any(glm::greaterThan(box.max, search.max - edge));
}
}  // namespace

/// a measurement in a helper process, waited for on a thread of its own
struct BoundsMeasurement::Elsewhere
{
   StopSource stop;
   MeasuringProcesses::Measured measured;
   std::atomic<bool> done = false;
};

/// a level being refined on a worker thread
struct BoundsMeasurement::Feed
{
   explicit Feed(BoundsRefinement start) : refinement(std::move(start))
   {
   }

   BoundsRefinement refinement;
   std::vector<float> distances;
   std::atomic<bool> done = false;
};

BoundsMeasurement::BoundsMeasurement(GeneratedScene code, CellBuffers buffers) : _code(std::move(code)), _buffers(std::move(buffers))
{
   startSearch();
}

BoundsMeasurement::~BoundsMeasurement()
{
   // a measurement still waiting for a free helper is not wanted any more
   if (_elsewhere)
   {
      _elsewhere->stop.requestStop();
   }
}

bool BoundsMeasurement::stepElsewhere(bool wait)
{
   if (!_elsewhere)
   {
      if (wait || !_code.volumes.empty() || !MeasuringProcesses::shared().isAvailable())
      {
         _here = true;
         return false;
      }
      // the thread keeps the shared state alive, so a measurement dropped meanwhile does not wait for it
      _elsewhere = std::make_shared<Elsewhere>();
      std::thread(
         [elsewhere = _elsewhere, code = _code.code, parameters = _code.parameters]
         {
            elsewhere->measured = MeasuringProcesses::shared().measure(code, parameters, elsewhere->stop.token());
            elsewhere->done = true;
         }
      ).detach();
      return true;
   }
   while (wait && !_elsewhere->done)
   {
      std::this_thread::yield();
   }
   if (!_elsewhere->done)
   {
      return true;
   }
   const auto& measured = _elsewhere->measured;
   switch (measured.outcome)
   {
      case MeasuringProcesses::Outcome::Box:
         _result = measured.box;
         _done = true;
         break;
      case MeasuringProcesses::Outcome::NoBox:
         _done = true;
         break;
      case MeasuringProcesses::Outcome::Failed:
         _error = measured.error.empty() ? std::string("The measuring program did not build") : measured.error;
         _done = true;
         break;
      default:
         _here = true;
         break;
   }
   return false;
}

bool BoundsMeasurement::step(CellSamplerCache& programs, bool wait)
{
   auto unlimited = std::numeric_limits<std::size_t>::max();
   return step(programs, wait, unlimited);
}

bool BoundsMeasurement::step(CellSamplerCache& programs, bool wait, std::size_t& sample_budget)
{
   if (_done)
   {
      return true;
   }
   if (!_here && stepElsewhere(wait))
   {
      return false;
   }
   if (_done)
   {
      return true;
   }
   const auto* sampler = programs.find(_code.code, wait, _error);
   if (sampler == nullptr)
   {
      _done = !_error.empty();
      return _done;
   }
   if (_sampling)
   {
      if (!_buffers.isFinished(wait))
      {
         return false;
      }
      _sampling = false;
      feedLevel();
   }
   if (_feed)
   {
      if (wait)
      {
         while (!_feed->done)
         {
            std::this_thread::yield();
         }
      }
      if (!_feed->done)
      {
         return false;
      }
      _refinement.emplace(std::move(_feed->refinement));
      _feed.reset();
   }
   finishLevel();
   if (_done)
   {
      return true;
   }
   // the GPU works through queued levels in the frame they were queued in: too many at once make that frame slow
   if (sample_budget == 0)
   {
      return false;
   }
   sample_budget -= std::min(sample_budget, _refinement->sampleCount());
   if (!_parameters_uploaded)
   {
      _buffers.setParameters(_code.parameters);
      _parameters_uploaded = true;
   }
   VolumeTextures::shared().bind(_code);
   sampler->dispatch(*_refinement, _buffers);
   _sampling = true;
   return false;
}

bool BoundsMeasurement::isDone() const
{
   return _done;
}

const std::optional<Bounds>& BoundsMeasurement::result() const
{
   return _result;
}

const std::string& BoundsMeasurement::error() const
{
   return _error;
}

CellBuffers BoundsMeasurement::takeBuffers()
{
   return std::move(_buffers);
}

void BoundsMeasurement::startSearch()
{
   _refinement.emplace(searchCube(_search));
   _done = _refinement->isDone();
}

void BoundsMeasurement::feedLevel()
{
   auto feed = std::make_shared<Feed>(std::move(*_refinement));
   _refinement.reset();
   _buffers.readDistances(feed->refinement.sampleCount(), feed->distances);
   if (feed->distances.size() <= max_samples_on_caller)
   {
      feed->refinement.feed(feed->distances);
      _refinement.emplace(std::move(feed->refinement));
      return;
   }
   // the thread keeps the feed alive, so a measurement dropped meanwhile does not wait for it
   std::thread(
      [feed]
      {
         feed->refinement.feed(feed->distances);
         feed->done = true;
      }
   ).detach();
   _feed = std::move(feed);
}

void BoundsMeasurement::finishLevel()
{
   if (!_refinement || !_refinement->isDone())
   {
      return;
   }
   const auto& box = _refinement->result();
   if (!box && (_search == 0))
   {
      _done = true;  // empty
      return;
   }
   // a later cube without surface lies in a gap of a shape the first one cut off, such as below a car's floor
   if (box && !nearEdge(*box, searchCube(_search)))
   {
      _result = box;
      _done = true;
      return;
   }
   if (++_search == search_half_extents_mm.size())
   {
      _done = true;  // reaches past the largest cube: a half space
      return;
   }
   startSearch();
}
