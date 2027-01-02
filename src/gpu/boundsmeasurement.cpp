#include "gpu/boundsmeasurement.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <glm/common.hpp>
#include <limits>
#include <thread>
#include <utility>

#include "gpu/volumetextures.h"

namespace
{
// objects are looked for in cubes around the origin of these half sizes, in this order, until the box found keeps clear
// of the cube's edge; whatever still reaches it (a half space) keeps no box. The first cube is large, so far-apart
// parts (array copies) are all found. The smaller ones come next for fields that a modifier like Twist shrinks far
// away: their cells are fine enough to see past that halo, where the large cube takes the halo for surface.
constexpr std::array<float, 7> search_half_extents_mm{1000.0f, 64.0f, 256.0f, 4000.0f, 16000.0f, 64000.0f, 256000.0f};
// an object without a box after all of these is looked for around its own position, in cubes of these half sizes: far
// from the origin, a halo in the large cubes hides it and the small ones miss it, e.g. a twisted and bent branch
constexpr std::array<float, 4> own_half_extents_mm{64.0f, 256.0f, 512.0f, 1000.0f};
constexpr std::size_t search_count = search_half_extents_mm.size() + own_half_extents_mm.size();
// levels with more samples than this are refined on a worker thread: millions of them take the CPU tens of ms
constexpr std::size_t max_samples_on_caller = std::size_t{1} << 16;
}  // namespace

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

BoundsMeasurement::BoundsMeasurement(GeneratedScene code, CellBuffers buffers, const glm::vec3& position)
    : _code(std::move(code)), _buffers(std::move(buffers)), _position(position)
{
   startSearch();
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

Bounds BoundsMeasurement::currentCube() const
{
   if (aroundObject())
   {
      const auto half_extent = glm::vec3(own_half_extents_mm[_search - search_half_extents_mm.size()]);
      return {_position - half_extent, _position + half_extent};
   }
   const auto half_extent = glm::vec3(search_half_extents_mm[_search]);
   return {-half_extent, half_extent};
}

bool BoundsMeasurement::aroundObject() const
{
   return _search >= search_half_extents_mm.size();
}

void BoundsMeasurement::startSearch()
{
   _refinement.emplace(currentCube());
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
   if (const auto& inside = _refinement->surelyInside())
   {
      _surely_inside =
         _surely_inside ? Bounds{glm::min(_surely_inside->min, inside->min), glm::max(_surely_inside->max, inside->max)} : *inside;
   }
   if (!box && (_search == 0))
   {
      // nothing near the origin: the object is far away or empty, and the smaller cubes lie inside this one
      while (search_half_extents_mm[_search + 1] < search_half_extents_mm[0])
      {
         ++_search;
      }
   }
   // a later cube without surface lies in a gap of a shape the first one cut off, such as below a car's floor
   // around the object itself the box must hold all that any search saw, or it is one copy of an endless row
   const auto whole = box && !mayBeCutOff(*box, currentCube()) && (!aroundObject() || !_surely_inside || holds(*box, *_surely_inside));
   if (whole)
   {
      _result = box;
      _done = true;
      return;
   }
   if (++_search == search_count)
   {
      _done = true;  // reaches past every cube: a half space
      return;
   }
   startSearch();
}
