#include "core/sculpt.h"

#include "core/parallelfor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace sculpt
{
namespace
{
// How much one dab moves the surface, as a share of the radius at full strength. Dabs follow each other at a quarter
// of the radius, so a stroke at full strength raises the surface by about a third of the radius.
constexpr float height_per_dab = 0.12f;
constexpr float pinch_per_dab = 0.15f;        // share of the distance to the stroke a pinch pulls per dab
constexpr float spacing_share = 0.25f;        // dab distance along the stroke, as a share of the radius
constexpr float crease_width = 0.35f;         // the Dam Standard cut is this share of the radius wide
constexpr float crease_depth_per_dab = 0.5f;  // Dam Standard: how deep each dab cuts, as a share of the radius
constexpr float min_crease_cells = 2.0f;      // the Dam Standard cut is at least this many cells wide on each side
// Adding brushes leave the far side of thin parts alone: their effect fades out this share of the radius behind the
// dab's surface point, so a large brush on a thin plate does not fill the space behind it.
constexpr float reach_behind = 0.5f;
// After a dab the distances around it are made consistent again (see repair()), out to this many cells beyond its
// sphere, in this many passes.
constexpr int repair_margin_cells = 3;
constexpr int repair_passes = 2;
constexpr int border_cells = 2;  // adding brushes grow the grid when they come this close to its border
// a fast stroke puts this many dabs at most into one pass over the volume, so the block they share stays small
constexpr int max_batch_dabs = 8;
// Move: the brush reaches this much farther along the drag than the drag strictly needs to never fold space over itself
constexpr float move_fold_margin = 1.25f;
constexpr int move_search_steps = 20;         // halvings that find where a sample came from
constexpr float area_normal_share = 0.3f;     // the stroke's normal is measured over this share of the radius
constexpr int surface_steps = 3;              // steps that pull a point onto the surface
constexpr float surface_normal_cells = 0.5f;  // ...along the normal measured over this many cells either side
constexpr float default_samples_along_longest = 200.0f;
// a new grid leaves room around the model for sculpting outward: this share of its longest side, at least a few cells
constexpr float padding_share = 0.15f;
constexpr float padding_cells = 6.0f;
constexpr int max_bake_samples = 320;  // a new grid's largest side; sculpting may grow it up to max_grid_samples

/// \brief returns true when the brush adds material (and so may need a larger grid).
bool adds(const BrushSettings& settings)
{
   switch (settings.brush)
   {
      case Brush::Standard:
      case Brush::ClayBuildup:
      case Brush::Inflate:
         return !settings.invert;
      case Brush::DamStandard:
         return settings.invert;
      default:
         return false;
   }
}

/// \brief runs work(z) for every z from first to last, spread over the processor's cores.
template <typename Work>
void forEachSlice(int first, int last, const Work& work)
{
   if (last < first)
   {
      return;
   }
   parallelFor(static_cast<std::size_t>(last - first + 1), [&](std::size_t i) { work(first + static_cast<int>(i)); });
}

/// \brief a dense copy of a box of samples plus one sample all around, so a dab reads and writes plain arrays instead
/// of bricks, and every sample inside has its neighbours at hand.
struct Block
{
   glm::ivec3 lo{0};    //!< first sample a dab may change
   glm::ivec3 hi{0};    //!< last sample a dab may change
   glm::ivec3 size{0};  //!< samples held, with the border
   std::vector<float> values;

   std::size_t offset(const glm::ivec3& index) const
   {
      const glm::ivec3 local = index - lo + 1;
      return static_cast<std::size_t>(local.x + size.x * (local.y + static_cast<std::size_t>(size.y) * local.z));
   }

   float& operator[](const glm::ivec3& index)
   {
      return values[offset(index)];
   }

   float operator[](const glm::ivec3& index) const
   {
      return values[offset(index)];
   }

   /// \brief trilinear value at a point given in samples; outside the block it asks the volume
   float sample(const VoxelVolume& volume, const glm::vec3& point) const
   {
      const glm::vec3 grid = (point - volume.origin) / volume.cell_size;
      const glm::ivec3 base = glm::ivec3(glm::floor(grid));
      if (glm::any(glm::lessThan(base, lo - 1)) || glm::any(glm::greaterThan(base, hi)))
      {
         return volume.sample(point);
      }
      const glm::vec3 t = grid - glm::vec3(base);
      const std::size_t first = offset(base);
      const std::size_t dy = static_cast<std::size_t>(size.x);
      const std::size_t dz = dy * static_cast<std::size_t>(size.y);
      const float x00 = glm::mix(values[first], values[first + 1], t.x);
      const float x10 = glm::mix(values[first + dy], values[first + dy + 1], t.x);
      const float x01 = glm::mix(values[first + dz], values[first + dz + 1], t.x);
      const float x11 = glm::mix(values[first + dy + dz], values[first + dy + dz + 1], t.x);
      return glm::mix(glm::mix(x00, x10, t.y), glm::mix(x01, x11, t.y), t.z);
   }

   /// \brief smooth value at a point (a cubic B-spline over 4 x 4 x 4 samples): no kinks at the cell borders, so a
   /// strongly stretched copy (a long Move drag) shows no ripples. Falls back to sample() near the block's edge.
   float smoothSample(const VoxelVolume& volume, const glm::vec3& point) const
   {
      const glm::vec3 grid = (point - volume.origin) / volume.cell_size;
      const glm::ivec3 base = glm::ivec3(glm::floor(grid));
      if (glm::any(glm::lessThan(base - 1, lo - 1)) || glm::any(glm::greaterThan(base + 2, hi + 1)))
      {
         return sample(volume, point);
      }
      const glm::vec3 t = grid - glm::vec3(base);
      std::array<glm::vec3, 4> weights;
      const glm::vec3 one_minus = 1.0f - t;
      weights[0] = one_minus * one_minus * one_minus / 6.0f;
      weights[1] = (3.0f * t * t * t - 6.0f * t * t + 4.0f) / 6.0f;
      weights[2] = (-3.0f * t * t * t + 3.0f * t * t + 3.0f * t + 1.0f) / 6.0f;
      weights[3] = t * t * t / 6.0f;
      float result = 0.0f;
      for (int z = 0; z < 4; ++z)
      {
         for (int y = 0; y < 4; ++y)
         {
            const std::size_t row = offset(base + glm::ivec3(-1, y - 1, z - 1));
            float line = 0.0f;
            for (int x = 0; x < 4; ++x)
            {
               line += weights[static_cast<std::size_t>(x)].x * values[row + static_cast<std::size_t>(x)];
            }
            result += weights[static_cast<std::size_t>(y)].y * weights[static_cast<std::size_t>(z)].z * line;
         }
      }
      return result;
   }
};

Block readBlock(const VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi)
{
   Block block;
   block.lo = lo;
   block.hi = hi;
   block.size = hi - lo + 3;
   block.values.resize(static_cast<std::size_t>(block.size.x) * block.size.y * block.size.z);
   forEachSlice(
      lo.z - 1,
      hi.z + 1,
      [&](int z)
      {
         for (int y = lo.y - 1; y <= hi.y + 1; ++y)
         {
            for (int x = lo.x - 1; x <= hi.x + 1; ++x)
            {
               block[{x, y, z}] = volume.at({x, y, z});
            }
         }
      }
   );
   return block;
}

/// \brief returns a copy of the volume (sharing its bricks) with the block's values written in.
std::shared_ptr<const VoxelVolume> withBlock(const VoxelVolume& volume, const Block& block)
{
   auto result = std::make_shared<VoxelVolume>(volume);
   result->revision = nextVoxelRevision();
   const glm::ivec3 count = volume.brickCount();
   const glm::ivec3 first = block.lo / VoxelVolume::brick_size;
   const glm::ivec3 last = block.hi / VoxelVolume::brick_size;
   constexpr int brick = VoxelVolume::brick_size;
   // each slice of bricks also notes where the surface reaches: the new surface may reach further than the old
   // inside box
   std::vector<glm::ivec3> inside_first(static_cast<std::size_t>(last.z - first.z + 1), glm::ivec3(std::numeric_limits<int>::max()));
   std::vector<glm::ivec3> inside_last(inside_first.size(), glm::ivec3(std::numeric_limits<int>::min()));
   forEachSlice(
      first.z,
      last.z,
      [&](int bz)
      {
         glm::ivec3 lowest(std::numeric_limits<int>::max());
         glm::ivec3 highest(std::numeric_limits<int>::min());
         for (int by = first.y; by <= last.y; ++by)
         {
            for (int bx = first.x; bx <= last.x; ++bx)
            {
               const auto index = static_cast<std::size_t>(bx + count.x * (by + count.y * bz));
               auto data = std::make_shared<VoxelVolume::Brick>(*volume.bricks[index]);
               const glm::ivec3 base = glm::ivec3(bx, by, bz) * brick;
               const glm::ivec3 from = glm::max(base, block.lo);
               const glm::ivec3 to = glm::min(base + (brick - 1), block.hi);
               for (int z = from.z; z <= to.z; ++z)
               {
                  for (int y = from.y; y <= to.y; ++y)
                  {
                     for (int x = from.x; x <= to.x; ++x)
                     {
                        const glm::ivec3 sample(x, y, z);
                        const glm::ivec3 local = sample - base;
                        const float value = block[sample];
                        (*data)[static_cast<std::size_t>(local.x + brick * (local.y + brick * local.z))] = value;
                        if (value <= 0.0f)
                        {
                           lowest = glm::min(lowest, sample);
                           highest = glm::max(highest, sample);
                        }
                     }
                  }
               }
               result->bricks[index] = std::move(data);
            }
         }
         inside_first[static_cast<std::size_t>(bz - first.z)] = lowest;
         inside_last[static_cast<std::size_t>(bz - first.z)] = highest;
      }
   );
   glm::ivec3 lowest(std::numeric_limits<int>::max());
   glm::ivec3 highest(std::numeric_limits<int>::min());
   for (std::size_t i = 0; i < inside_first.size(); ++i)
   {
      lowest = glm::min(lowest, inside_first[i]);
      highest = glm::max(highest, inside_last[i]);
   }
   includeInsideSamples(*result, lowest, highest);
   return result;
}

float square(float value)
{
   return value * value;
}

/// \brief brings the distances in the block back towards true distances after a dab: no sample may lie farther from
/// the surface than a neighbour on the same side plus the step between them, nor farther than where the surface
/// crosses the step to a neighbour on the other side. A dab that adds material leaves the old, too large distances
/// around it, and rays stepping by them would pass through the new surface. The passes only ever shrink values, and
/// keep each crossing between two samples where it was, so the surface keeps its position. Only samples within reach of
/// one of the centres are looked at.
void repair(
   Block& block,
   float cell_size,
   const std::vector<glm::vec3>& centers_in_samples,
   float reach_in_samples,
   int passes = repair_passes
)
{
   struct Neighbour
   {
      std::ptrdiff_t offset;
      float step;
   };
   const auto dy = static_cast<std::ptrdiff_t>(block.size.x);
   const auto dz = dy * block.size.y;
   std::vector<Neighbour> neighbours;
   for (int z = -1; z <= 1; ++z)
   {
      for (int y = -1; y <= 1; ++y)
      {
         for (int x = -1; x <= 1; ++x)
         {
            if ((x != 0) || (y != 0) || (z != 0))
            {
               neighbours.push_back({x + dy * y + dz * z, cell_size * std::sqrt(static_cast<float>(x * x + y * y + z * z))});
            }
         }
      }
   }
   std::vector<float> previous;
   for (int pass = 0; pass < passes; ++pass)
   {
      previous = block.values;
      forEachSlice(
         block.lo.z,
         block.hi.z,
         [&](int z)
         {
            for (int y = block.lo.y; y <= block.hi.y; ++y)
            {
               // the row only needs the stretch that runs through one of the reach spheres
               int first = block.hi.x + 1;
               int last = block.lo.x - 1;
               for (const glm::vec3& center : centers_in_samples)
               {
                  const float left =
                     square(reach_in_samples) - square(static_cast<float>(y) - center.y) - square(static_cast<float>(z) - center.z);
                  if (left >= 0.0f)
                  {
                     const float half = std::sqrt(left);
                     first = std::min(first, static_cast<int>(std::ceil(center.x - half)));
                     last = std::max(last, static_cast<int>(std::floor(center.x + half)));
                  }
               }
               for (int x = std::max(first, block.lo.x); x <= std::min(last, block.hi.x); ++x)
               {
                  const glm::vec3 here(x, y, z);
                  const auto near = [&](const glm::vec3& center) { return glm::length(here - center) <= reach_in_samples; };
                  if ((centers_in_samples.size() > 1) && std::none_of(centers_in_samples.begin(), centers_in_samples.end(), near))
                  {
                     continue;
                  }
                  const auto at = static_cast<std::ptrdiff_t>(block.offset({x, y, z}));
                  const float value = previous[static_cast<std::size_t>(at)];
                  const bool inside = value < 0.0f;
                  float magnitude = std::abs(value);
                  const bool next_to_surface = magnitude <= cell_size;
                  for (const Neighbour& neighbour : neighbours)
                  {
                     const float next = previous[static_cast<std::size_t>(at + neighbour.offset)];
                     if ((next < 0.0f) != inside)
                     {
                        // the surface crosses the step to this neighbour where the two values say; a field steeper
                        // than that (a long Move drag) is scaled down on both sides, which keeps the crossing in place
                        magnitude = std::min(magnitude, neighbour.step * std::abs(value) / (std::abs(value) + std::abs(next)));
                     }
                     else if (!next_to_surface)
                     {
                        magnitude = std::min(magnitude, std::abs(next) + neighbour.step);
                     }
                  }
                  block.values[static_cast<std::size_t>(at)] = inside ? -magnitude : magnitude;
               }
            }
         }
      );
   }
}

/// \brief returns the steepest the falloff gets, in weight per radius.
float steepestFalloff(Falloff falloff)
{
   constexpr int steps = 256;
   float steepest = 0.0f;
   for (int i = 0; i < steps; ++i)
   {
      const float a = static_cast<float>(i) / steps;
      const float b = static_cast<float>(i + 1) / steps;
      steepest = std::max(steepest, std::abs(falloffWeight(falloff, b) - falloffWeight(falloff, a)) * steps);
   }
   return steepest;
}

/// \brief the Move brush's map, as in ZBrush: every point moves by the drag times the brush's weight where it started,
/// so the whole area under the brush travels as one piece and a long drag pulls out a broad lump. Ahead of the brush
/// (along the drag) the weight reaches just far enough that no point overtakes another, so the map never folds space
/// over itself and every point after the move came from exactly one start; across the drag and behind the brush it
/// keeps its radius, so the far side of a part stays where it is.
class MoveWarp
{
public:
   MoveWarp(const Dab& dab, const BrushSettings& settings, float radius)
       : _center(dab.center), _drag(dab.move), _radius(radius), _falloff(settings.falloff)
   {
      const float length = glm::length(_drag);
      _direction = (length > 0.0f) ? _drag / length : glm::vec3(0.0f, 0.0f, 1.0f);
      // a point ahead moves less than one behind it by the drag times the weight's change between them; stretching
      // the weight along the drag keeps that change below their distance
      _stretch = std::max(1.0f, length * steepestFalloff(_falloff) * move_fold_margin / radius);
   }

   /// \brief returns half the size, per axis, of a box around the brush centre that holds every start it moves.
   glm::vec3 reach() const
   {
      const glm::vec3 squared = _direction * _direction;
      return _radius * glm::sqrt(1.0f + (_stretch * _stretch - 1.0f) * squared);
   }

   /// \brief returns the box (lowest and highest corner) around every point the move changes: a round tube of the
   /// radius from the brush centre to the end of the drag, and the stretched cap ahead of the end. Only that cap
   /// reaches farther than the radius, so a long drag needs no room behind the brush.
   std::pair<glm::vec3, glm::vec3> box() const
   {
      const glm::vec3 end = _center + _drag;
      glm::vec3 lo = glm::min(_center, end) - _radius;
      glm::vec3 hi = glm::max(_center, end) + _radius;
      const glm::vec3 ahead = reach();
      for (int axis = 0; axis < 3; ++axis)
      {
         if (_direction[axis] >= 0.0f)
         {
            hi[axis] = std::max(hi[axis], end[axis] + ahead[axis]);
         }
         else
         {
            lo[axis] = std::min(lo[axis], end[axis] - ahead[axis]);
         }
      }
      return {lo, hi};
   }

   /// \brief returns where the point at p came from, or nothing when the move leaves it where it is.
   std::optional<glm::vec3> start(const glm::vec3& p) const
   {
      // the starts that can land on p lie between p and p - drag; their nearest one to the brush must be inside it
      const glm::vec3 offset = p - _center;
      const float along = glm::dot(offset, _direction);
      const glm::vec3 across = offset - _direction * along;
      const float length = glm::length(_drag);
      const float nearest = std::clamp(along, 0.0f, length);
      const float ahead = along - nearest;  // the nearest start is ahead of the brush only when p is ahead of the drag
      if (glm::dot(across, across) + square((ahead > 0.0f) ? (ahead / _stretch) : ahead) >= _radius * _radius)
      {
         return std::nullopt;
      }
      // the start is p - u * drag where weight(start) = u; weight(p - u * drag) - u only falls as u grows
      float lo = 0.0f;
      float hi = 1.0f;
      for (int step = 0; step < move_search_steps; ++step)
      {
         const float mid = 0.5f * (lo + hi);
         ((weight(p - _drag * mid) > mid) ? lo : hi) = mid;
      }
      return p - _drag * (0.5f * (lo + hi));
   }

private:
   float weight(const glm::vec3& start) const
   {
      const glm::vec3 offset = start - _center;
      const float along = glm::dot(offset, _direction);
      const glm::vec3 across = offset - _direction * along;
      const float scaled = (along > 0.0f) ? (along / _stretch) : along;
      return falloffWeight(_falloff, std::sqrt(glm::dot(across, across) + square(scaled)) / _radius);
   }

   glm::vec3 _center;
   glm::vec3 _drag;
   glm::vec3 _direction{0.0f, 0.0f, 1.0f};
   float _radius;
   float _stretch = 1.0f;
   Falloff _falloff;
};

/// \brief returns the direction a field grows fastest at a point, measured over step either side; nothing when it is
/// flat there.
template <typename Field>
std::optional<glm::vec3> fieldNormal(const Field& field, const glm::vec3& point, float step)
{
   const glm::vec3 gradient{
      field(point + glm::vec3(step, 0, 0)) - field(point - glm::vec3(step, 0, 0)),
      field(point + glm::vec3(0, step, 0)) - field(point - glm::vec3(0, step, 0)),
      field(point + glm::vec3(0, 0, step)) - field(point - glm::vec3(0, 0, step)),
   };
   const float length = glm::length(gradient);
   return (length > 0.0f) ? std::optional<glm::vec3>(gradient / length) : std::nullopt;
}

/// \brief returns the point pulled onto a field's surface, along its normal measured over step.
template <typename Field>
glm::vec3 pulledOnto(const Field& field, const glm::vec3& point, float step)
{
   glm::vec3 result = point;
   for (int i = 0; i < surface_steps; ++i)
   {
      result -= fieldNormal(field, result, step).value_or(glm::vec3(0.0f, 0.0f, 1.0f)) * field(result);
   }
   return result;
}

/// \brief applies one dab of any brush but Move to the block, reading the block as it was before the dab.
void stamp(Block& block, const VoxelVolume& source, const BrushSettings& settings, const Dab& dab, const BrushMask& mask)
{
   const float radius = std::max(settings.radius_mm, 1e-3f);
   const float cell = source.cell_size;
   const glm::ivec3 lo = glm::max(glm::ivec3(glm::floor((dab.center - radius - source.origin) / cell)), block.lo);
   const glm::ivec3 hi = glm::min(glm::ivec3(glm::ceil((dab.center + radius - source.origin) / cell)), block.hi);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return;
   }
   const Block& old = block;
   const float sign = settings.invert ? -1.0f : 1.0f;
   const float strength = std::clamp(settings.strength, 0.0f, 1.0f);
   const float height = strength * radius * height_per_dab;
   const glm::vec3 normal = glm::normalize(dab.normal);
   const auto oldAt = [&](const glm::ivec3& index) { return old[index]; };
   const auto oldSample = [&](const glm::vec3& point) { return old.sample(source, point); };
   const glm::ivec3 size = hi - lo + 1;
   std::vector<float> results(static_cast<std::size_t>(size.x) * size.y * size.z);
   forEachSlice(
      lo.z,
      hi.z,
      [&](int z)
      {
         for (int y = lo.y; y <= hi.y; ++y)
         {
            // only the stretch of the row inside the brush changes
            const glm::vec3 row = source.origin + glm::vec3(0.0f, static_cast<float>(y), static_cast<float>(z)) * cell - dab.center;
            const float left = square(radius) - square(row.y) - square(row.z);
            const float half = std::sqrt(std::max(left, 0.0f)) / cell;
            const float middle = (dab.center.x - source.origin.x) / cell;
            const int first = (left > 0.0f) ? std::max(lo.x, static_cast<int>(std::floor(middle - half))) : hi.x + 1;
            const int last = (left > 0.0f) ? std::min(hi.x, static_cast<int>(std::ceil(middle + half))) : lo.x - 1;
            for (int x = lo.x; x <= hi.x; ++x)
            {
               const glm::ivec3 index{x, y, z};
               const glm::ivec3 local = index - lo;
               float& out = results[static_cast<std::size_t>(local.x + size.x * (local.y + static_cast<std::size_t>(size.y) * local.z))];
               out = old[index];
               if ((x < first) || (x > last))
               {
                  continue;
               }
               const glm::vec3 p = source.origin + glm::vec3(index) * cell;
               const float weight = falloffWeight(settings.falloff, glm::length(p - dab.center) / radius);
               if (weight <= 0.0f)
               {
                  continue;
               }
               const float d = old[index];
               const float along = glm::dot(p - dab.center, normal);
               const float front = std::clamp(1.0f + along / (reach_behind * radius), 0.0f, 1.0f);
               float result = d;
               switch (settings.brush)
               {
                  case Brush::Standard:
                     result = oldSample(p - normal * (sign * height * weight * front));
                     break;
                  case Brush::Inflate:
                     result = d - sign * height * weight * front;
                     break;
                  case Brush::ClayBuildup:
                  {
                     // a plane one layer above (or below) the surface; the layer fills up to it, or cuts down to it
                     const float plane = along - sign * height;
                     const float target = settings.invert ? std::max(d, plane) : std::min(d, plane);
                     result = glm::mix(d, target, weight * front);
                     break;
                  }
                  case Brush::Flatten:
                     result = glm::mix(d, along, std::min(1.0f, weight * front * strength * 0.5f));
                     break;
                  case Brush::Smooth:
                  {
                     const float average =
                        (oldAt(index + glm::ivec3(1, 0, 0)) + oldAt(index - glm::ivec3(1, 0, 0)) + oldAt(index + glm::ivec3(0, 1, 0)) +
                         oldAt(index - glm::ivec3(0, 1, 0)) + oldAt(index + glm::ivec3(0, 0, 1)) + oldAt(index - glm::ivec3(0, 0, 1))) /
                        6.0f;
                     result = glm::mix(d, average, std::min(1.0f, weight * strength));
                     break;
                  }
                  case Brush::Move:
                     break;
                  case Brush::Pinch:
                  case Brush::DamStandard:
                  {
                     glm::vec3 towards = dab.center - p;
                     towards -= normal * glm::dot(towards, normal);
                     result = oldSample(p - towards * (sign * pinch_per_dab * strength * weight));
                     if (settings.brush == Brush::DamStandard)
                     {
                        // the cut is narrow and sharp; it carves unless inverted
                        // never narrower than the grid can hold, or the cut would vanish between the samples
                        const float width = std::max(crease_width * radius, min_crease_cells * cell);
                        const float cut = falloffWeight(Falloff::Sharp, glm::length(p - dab.center) / width);
                        result += sign * strength * radius * crease_depth_per_dab * cut;
                     }
                     break;
                  }
               }
               out = glm::mix(d, result, mask.freedom(p));
            }
         }
      }
   );
   // the results go in only now, so every sample of the dab read the block as it was
   forEachSlice(
      lo.z,
      hi.z,
      [&](int z)
      {
         for (int y = lo.y; y <= hi.y; ++y)
         {
            const glm::ivec3 local = glm::ivec3(0, y, z) - lo;
            const float* row = results.data() + static_cast<std::size_t>(size.x) * (local.y + static_cast<std::size_t>(size.y) * local.z);
            std::copy(row, row + size.x, &block[{lo.x, y, z}]);
         }
      }
   );
}

/// \brief applies a row of dabs of any brush but Move, without mirroring: the samples they reach are read once, every
/// dab changes them in turn, and the distances are repaired and written back once, so a fast stroke with a big brush
/// pays for the block once a frame instead of once a dab.
std::shared_ptr<const VoxelVolume>
applyBatch(std::shared_ptr<const VoxelVolume> volume, const BrushSettings& settings, const std::vector<Dab>& dabs, const BrushMask& mask)
{
   if (dabs.empty())
   {
      return volume;
   }
   const float radius = std::max(settings.radius_mm, 1e-3f);
   // the dabs after the first sit on the surface the ones before them left (see below); that is at most their
   // heights away from where they were placed
   const float height = std::clamp(settings.strength, 0.0f, 1.0f) * radius * height_per_dab;
   const float shift = std::min(height * static_cast<float>(dabs.size() - 1), radius);
   glm::vec3 box_lo(std::numeric_limits<float>::max());
   glm::vec3 box_hi(std::numeric_limits<float>::lowest());
   for (const Dab& dab : dabs)
   {
      box_lo = glm::min(box_lo, dab.center - (radius + shift));
      box_hi = glm::max(box_hi, dab.center + (radius + shift));
   }
   if (adds(settings))
   {
      const float border = border_cells * volume->cell_size;
      if (glm::any(glm::lessThan(box_lo, volume->boxMin() + border)) || glm::any(glm::greaterThan(box_hi, volume->boxMax() - border)))
      {
         // growing costs a frame, so it takes a brush radius more: a stroke along the border then grows it seldom
         const glm::vec3 slack(border + radius);
         volume = grownToCover(volume, box_lo - slack, box_hi + slack);
      }
   }
   const float cell = volume->cell_size;
   const int margin = repair_margin_cells + 1;
   const glm::ivec3 lo = glm::max(glm::ivec3(glm::floor((box_lo - volume->origin) / cell)) - margin, glm::ivec3(0));
   const glm::ivec3 hi = glm::min(glm::ivec3(glm::ceil((box_hi - volume->origin) / cell)) + margin, volume->size - 1);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return volume;
   }
   Block block = readBlock(*volume, lo, hi);
   std::vector<glm::vec3> centers;
   const auto field = [&](const glm::vec3& at) { return block.sample(*volume, at); };
   const glm::vec3 inner_lo = volume->origin + glm::vec3(lo) * cell + radius;
   const glm::vec3 inner_hi = volume->origin + glm::vec3(hi) * cell - radius;
   for (std::size_t i = 0; i < dabs.size(); ++i)
   {
      // a dab placed before the ones ahead of it went in would sit under the clay they added: it moves onto the
      // surface as it is now, so a fast stroke builds up as evenly as a slow one
      Dab dab = dabs[i];
      if (i > 0)
      {
         dab.center = glm::clamp(pulledOnto(field, dab.center, cell * surface_normal_cells), inner_lo, inner_hi);
         dab.normal = fieldNormal(field, dab.center, std::max(cell, radius * area_normal_share)).value_or(dab.normal);
      }
      stamp(block, *volume, settings, dab, mask);
      centers.push_back((dab.center - volume->origin) / cell);
   }
   repair(block, cell, centers, radius / cell + repair_margin_cells);
   return withBlock(*volume, block);
}

/// \brief squared distances along one line of samples (Felzenszwalb and Huttenlocher's lower envelope of parabolas):
/// out[i] is the smallest (i - j)^2 + f[j]; f is 0 at the samples measured from and max() elsewhere.
void squaredDistanceLine(const std::vector<float>& f, std::vector<float>& out, std::vector<int>& hull, std::vector<float>& bounds)
{
   constexpr float far = std::numeric_limits<float>::max();
   const int n = static_cast<int>(f.size());
   hull.assign(static_cast<std::size_t>(n), 0);
   bounds.assign(static_cast<std::size_t>(n) + 1, 0.0f);
   const auto at = [&](int i) { return f[static_cast<std::size_t>(i)]; };
   int k = -1;
   for (int q = 0; q < n; ++q)
   {
      if (at(q) >= far)
      {
         continue;
      }
      float crossing = -far;
      while (k >= 0)
      {
         const int v = hull[static_cast<std::size_t>(k)];
         crossing = ((at(q) + static_cast<float>(q) * q) - (at(v) + static_cast<float>(v) * v)) / static_cast<float>(2 * (q - v));
         if (crossing > bounds[static_cast<std::size_t>(k)])
         {
            break;
         }
         --k;
      }
      ++k;
      hull[static_cast<std::size_t>(k)] = q;
      bounds[static_cast<std::size_t>(k)] = (k == 0) ? -far : crossing;
      bounds[static_cast<std::size_t>(k) + 1] = far;
   }
   if (k < 0)
   {
      std::fill(out.begin(), out.end(), far);
      return;
   }
   int j = 0;
   for (int q = 0; q < n; ++q)
   {
      while (bounds[static_cast<std::size_t>(j) + 1] < static_cast<float>(q))
      {
         ++j;
      }
      const int v = hull[static_cast<std::size_t>(j)];
      out[static_cast<std::size_t>(q)] = static_cast<float>(q - v) * static_cast<float>(q - v) + at(v);
   }
}

/// \brief turns squared, 0 at the samples measured from and max() elsewhere, into the squared distance (in cells) from
/// every sample of a grid of this size to the nearest of them.
void squaredDistances(std::vector<float>& squared, const glm::ivec3& size)
{
   const std::array<std::size_t, 3> strides{1, static_cast<std::size_t>(size.x), static_cast<std::size_t>(size.x) * size.y};
   for (int axis = 0; axis < 3; ++axis)
   {
      const int length = size[axis];
      const int across = size[(axis + 1) % 3];
      const int lines = size[(axis + 2) % 3];
      parallelFor(
         static_cast<std::size_t>(lines),
         [&](std::size_t b)
         {
            std::vector<float> line(static_cast<std::size_t>(length));
            std::vector<float> out(line.size());
            std::vector<int> hull;
            std::vector<float> bounds;
            for (int a = 0; a < across; ++a)
            {
               const std::size_t first = strides[static_cast<std::size_t>((axis + 1) % 3)] * static_cast<std::size_t>(a) +
                                         strides[static_cast<std::size_t>((axis + 2) % 3)] * b;
               const std::size_t stride = strides[static_cast<std::size_t>(axis)];
               for (int i = 0; i < length; ++i)
               {
                  line[static_cast<std::size_t>(i)] = squared[first + stride * static_cast<std::size_t>(i)];
               }
               squaredDistanceLine(line, out, hull, bounds);
               for (int i = 0; i < length; ++i)
               {
                  squared[first + stride * static_cast<std::size_t>(i)] = out[static_cast<std::size_t>(i)];
               }
            }
         }
      );
   }
}

/// \brief applies one drag of the Move brush without mirroring, always from the stroke's first volume.
std::shared_ptr<const VoxelVolume> moveOnce(const VoxelVolume& source, const BrushSettings& settings, const Dab& dab, const BrushMask& mask)
{
   const float radius = std::max(settings.radius_mm, 1e-3f);
   const MoveWarp warp(dab, settings, radius);
   const auto [box_lo, box_hi] = warp.box();
   const float cell = source.cell_size;
   const int margin = repair_margin_cells + 1;
   const glm::ivec3 lo = glm::max(glm::ivec3(glm::floor((box_lo - source.origin) / cell)) - margin, glm::ivec3(0));
   const glm::ivec3 hi = glm::min(glm::ivec3(glm::ceil((box_hi - source.origin) / cell)) + margin, source.size - 1);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return std::make_shared<VoxelVolume>(source);
   }
   const Block old = readBlock(source, lo, hi);
   Block next = old;
   forEachSlice(
      lo.z,
      hi.z,
      [&](int z)
      {
         for (int y = lo.y; y <= hi.y; ++y)
         {
            for (int x = lo.x; x <= hi.x; ++x)
            {
               const glm::ivec3 index{x, y, z};
               // read smoothly: a long drag stretches the old grid, and the kinks of plain trilinear reads would
               // show as ripples
               const glm::vec3 point = source.origin + glm::vec3(index) * cell;
               if (const auto start = warp.start(point))
               {
                  next[index] = glm::mix(old[index], old.smoothSample(source, *start), mask.freedom(point));
               }
            }
         }
      }
   );
   repair(
      next, cell, {((box_lo + box_hi) * 0.5f - source.origin) / cell}, 0.5f * glm::length(box_hi - box_lo) / cell + repair_margin_cells
   );
   return withBlock(source, next);
}
}  // namespace

const char* brushName(Brush brush)
{
   switch (brush)
   {
      case Brush::Standard:
         return "Standard";
      case Brush::ClayBuildup:
         return "Clay Buildup";
      case Brush::Inflate:
         return "Inflate";
      case Brush::Smooth:
         return "Smooth";
      case Brush::Move:
         return "Move";
      case Brush::Flatten:
         return "Flatten";
      case Brush::Pinch:
         return "Pinch";
      case Brush::DamStandard:
         return "Dam Standard";
   }
   return "Standard";
}

const char* falloffName(Falloff falloff)
{
   switch (falloff)
   {
      case Falloff::Smooth:
         return "Smooth";
      case Falloff::Sharp:
         return "Sharp";
      case Falloff::Flat:
         return "Flat";
      case Falloff::Linear:
         return "Linear";
   }
   return "Smooth";
}

float falloffWeight(Falloff falloff, float t)
{
   if (t >= 1.0f)
   {
      return 0.0f;
   }
   t = std::max(t, 0.0f);
   switch (falloff)
   {
      case Falloff::Smooth:
      {
         const float s = 1.0f - t * t;
         return s * s;
      }
      case Falloff::Sharp:
      {
         const float s = 1.0f - t;
         return s * s * s;
      }
      case Falloff::Flat:
      {
         const float s = std::clamp((t - 0.7f) / 0.3f, 0.0f, 1.0f);
         return 1.0f - s * s * (3.0f - 2.0f * s);
      }
      case Falloff::Linear:
         return 1.0f - t;
   }
   return 0.0f;
}

float dabSpacing(const BrushSettings& settings)
{
   return std::max(settings.radius_mm * spacing_share, 1e-3f);
}

std::vector<glm::vec3> mirrorFactors(const glm::bvec3& symmetry)
{
   std::vector<glm::vec3> mirrors{glm::vec3(1.0f)};
   for (int axis = 0; axis < 3; ++axis)
   {
      if (!symmetry[axis])
      {
         continue;
      }
      const auto count = mirrors.size();
      for (std::size_t i = 0; i < count; ++i)
      {
         glm::vec3 mirrored = mirrors[i];
         mirrored[axis] = -mirrored[axis];
         mirrors.push_back(mirrored);
      }
   }
   return mirrors;
}

DabPath::DabPath(float spacing) : _spacing(std::max(spacing, 1e-3f))
{
}

std::vector<glm::vec3> DabPath::moveTo(const glm::vec3& point)
{
   if (!_started)
   {
      _started = true;
      _last = point;
      return {point};
   }
   const glm::vec3 offset = point - _last;
   const int steps = static_cast<int>(glm::length(offset) / _spacing);
   std::vector<glm::vec3> dabs;
   if (steps == 0)
   {
      return dabs;
   }
   const glm::vec3 step = offset * (_spacing / glm::length(offset));
   for (int i = 0; i < steps; ++i)
   {
      _last += step;
      dabs.push_back(_last);
   }
   return dabs;
}

namespace
{
/// \brief applies a row of dabs and their mirrored copies, one after the other, in one pass over the volume: the same
/// result as applying them one by one, but a fast stroke with a big brush reads, repairs and writes the samples once.
std::shared_ptr<const VoxelVolume> applyDabs(
   const VoxelVolume& volume,
   const BrushSettings& settings,
   const std::vector<Dab>& dabs,
   const VoxelVolume& stroke_start,
   const BrushMask& mask
)
{
   const std::vector<glm::vec3> mirrors = mirrorFactors(settings.symmetry);
   std::shared_ptr<const VoxelVolume> result = std::make_shared<VoxelVolume>(volume);
   for (std::size_t i = 0; i < mirrors.size(); ++i)
   {
      const glm::vec3& m = mirrors[i];
      std::vector<Dab> mirrored = dabs;
      for (Dab& dab : mirrored)
      {
         dab.center *= m;
         dab.normal *= m;
         dab.move *= m;
      }
      if (settings.brush != Brush::Move)
      {
         result = applyBatch(result, settings, mirrored, mask);
         continue;
      }
      for (const Dab& dab : mirrored)
      {
         // Move always starts from the stroke's first volume, so the drag never adds up frame by frame; the mirrored
         // drags then go on top of it
         result = (i == 0) ? moveOnce(stroke_start, settings, dab, mask) : moveOnce(*result, settings, dab, mask);
      }
   }
   return result;
}

}  // namespace

std::shared_ptr<const VoxelVolume>
applyDab(const VoxelVolume& volume, const BrushSettings& settings, const Dab& dab, const VoxelVolume& stroke_start, const BrushMask& mask)
{
   return applyDabs(volume, settings, {dab}, stroke_start, mask);
}

float BrushMask::freedom(const glm::vec3& point) const
{
   if (grid.bricks.empty())
   {
      return 1.0f;
   }
   const glm::ivec3 index = glm::ivec3(glm::round((point - origin) / cell_size));
   return 1.0f - static_cast<float>(grid.at(index)) / 255.0f;
}

BrushMask brushMask(const SparseGrid<std::uint8_t>& grid, const VoxelVolume& volume)
{
   BrushMask mask;
   if (grid.matches(volume) && !grid.empty())
   {
      mask.grid = grid;
   }
   mask.origin = volume.origin;
   mask.cell_size = volume.cell_size;
   return mask;
}

glm::vec3 areaNormal(const VoxelVolume& volume, const glm::vec3& point, float radius)
{
   const auto field = [&](const glm::vec3& at) { return volume.sample(at); };
   return fieldNormal(field, point, std::max(volume.cell_size, radius * area_normal_share)).value_or(volume.normal(point));
}

glm::vec3 onSurface(const VoxelVolume& volume, const glm::vec3& point)
{
   const auto field = [&](const glm::vec3& at) { return volume.sample(at); };
   return pulledOnto(field, point, volume.cell_size * surface_normal_cells);
}

Stroke::Stroke(std::shared_ptr<const VoxelVolume> volume, const BrushSettings& settings, const SparseGrid<std::uint8_t>& mask)
    : _start(volume), _volume(std::move(volume)), _settings(settings), _mask(brushMask(mask, *_start))
{
}

void Stroke::moveTo(const glm::vec3& point)
{
   if (!_started)
   {
      _started = true;
      _last = onSurface(*_volume, point);
      if (_settings.brush == Brush::Move)
      {
         _grab_normal = areaNormal(*_volume, _last, _settings.radius_mm);
         return;
      }
      place(_last);
      return;
   }
   if (_settings.brush == Brush::Move)
   {
      return;
   }
   // walk along the surface towards the point's place on it, a dab every spacing; the count is fixed up front, so a
   // surface that rises under the brush never piles dabs onto one spot
   const float spacing = dabSpacing(_settings);
   const glm::vec3 target = onSurface(*_volume, point);
   const glm::vec3 offset = target - _last;
   const int steps = static_cast<int>(glm::length(offset) / spacing);
   if (steps == 0)
   {
      return;
   }
   // the dabs of one move go in together (see applyDabs), placed on the surface as it was before them
   const glm::vec3 from = _last;
   const glm::vec3 step = offset * (spacing / glm::length(offset));
   std::vector<Dab> dabs;
   for (int i = 1; i <= steps; ++i)
   {
      _last = onSurface(*_volume, from + step * static_cast<float>(i));
      Dab dab;
      dab.center = _last;
      dab.normal = areaNormal(*_volume, _last, _settings.radius_mm);
      dabs.push_back(dab);
      if ((static_cast<int>(dabs.size()) == max_batch_dabs) || (i == steps))
      {
         _volume = applyDabs(*_volume, _settings, dabs, *_start, _mask);
         _dabs += static_cast<int>(dabs.size());
         dabs.clear();
      }
   }
}

void Stroke::drag(const glm::vec3& offset)
{
   if (!_started || (_settings.brush != Brush::Move))
   {
      return;
   }
   // the drag reads from the volume the stroke started with, so that one grows when the drag nears the border
   Dab dab;
   dab.center = _last;
   dab.normal = _grab_normal;
   dab.move = offset;
   const auto [moved_lo, moved_hi] = MoveWarp(dab, _settings, std::max(_settings.radius_mm, 1e-3f)).box();
   glm::vec3 lo = moved_lo - border_cells * _start->cell_size;
   glm::vec3 hi = moved_hi + border_cells * _start->cell_size;
   for (int axis = 0; axis < 3; ++axis)
   {
      if (_settings.symmetry[axis])
      {
         lo[axis] = std::min(lo[axis], -hi[axis]);
         hi[axis] = std::max(hi[axis], -lo[axis]);
      }
   }
   _start = grownToCover(_start, lo, hi);
   _volume = applyDab(*_volume, _settings, dab, *_start, _mask);
   ++_dabs;
}

void Stroke::finish()
{
   if (_started && (_settings.brush == Brush::Move) && (_volume != _start))
   {
      _volume = boundedBySurface(_volume);
   }
}

const std::shared_ptr<const VoxelVolume>& Stroke::volume() const
{
   return _volume;
}

int Stroke::dabCount() const
{
   return _dabs;
}

const BrushSettings& Stroke::settings() const
{
   return _settings;
}

void Stroke::place(const glm::vec3& center)
{
   Dab dab;
   dab.center = center;
   dab.normal = areaNormal(*_volume, center, _settings.radius_mm);
   _volume = applyDab(*_volume, _settings, dab, *_start, _mask);
   ++_dabs;
}

float defaultCellSize(const Bounds& box)
{
   const glm::vec3 extent = glm::max(box.max - box.min, glm::vec3(0.0f));
   const float longest = std::max({extent.x, extent.y, extent.z, 1e-3f});
   const float raw = longest / default_samples_along_longest;
   const float power = std::pow(10.0f, std::floor(std::log10(raw)));
   float result = power;
   for (const float step : {1.0f, 2.0f, 2.5f, 5.0f, 10.0f})
   {
      // the plain number nearest to the wanted size, by ratio
      if (std::abs(std::log(step * power / raw)) < std::abs(std::log(result / raw)))
      {
         result = step * power;
      }
   }
   return result;
}

GridPlacement gridAround(const Bounds& box, float cell_size)
{
   const glm::vec3 extent = glm::max(box.max - box.min, glm::vec3(0.0f));
   const float longest = std::max({extent.x, extent.y, extent.z});
   GridPlacement placement;
   placement.cell_size = std::max(cell_size, 1e-4f);
   for (int attempt = 0; attempt < 8; ++attempt)
   {
      const float padding = std::max(padding_cells * placement.cell_size, padding_share * longest);
      const glm::ivec3 samples = glm::ivec3(glm::ceil((extent + 2.0f * padding) / placement.cell_size)) + 1;
      placement.size = roundUpToBricks(samples);
      const int largest = std::max({placement.size.x, placement.size.y, placement.size.z});
      if (largest <= max_bake_samples)
      {
         break;
      }
      placement.cell_size *= static_cast<float>(largest) / static_cast<float>(max_bake_samples) * 1.01f;
   }
   const glm::vec3 center = (box.min + box.max) * 0.5f;
   placement.origin = center - glm::vec3(placement.size - 1) * (placement.cell_size * 0.5f);
   return placement;
}

Scene objectSpaceScene(const SceneObject& object, const NodeLibrary& library)
{
   SceneObject copy = object;
   copy.visible = true;
   copy.transform = Transform{};
   std::erase_if(
      copy.modifiers,
      [&](const NodeInstance& modifier)
      {
         const NodeType* type = library.find(modifier.type_id);
         return (type != nullptr) && type->parent_space;
      }
   );
   Scene scene;
   scene.root().children.push_back(std::move(copy));
   return scene;
}

namespace
{
const SceneObject* firstShape(const SceneObject& object)
{
   if (object.visible && ((object.kind == SceneObject::Kind::Shape) || (object.kind == SceneObject::Kind::Volume)))
   {
      return &object;
   }
   for (const auto& child : object.children)
   {
      if (const auto* found = firstShape(child))
      {
         return found;
      }
   }
   return nullptr;
}
}  // namespace

SceneObject sculptObjectFrom(const SceneObject& original, std::shared_ptr<const VoxelVolume> volume, const NodeLibrary& library)
{
   SceneObject result;
   result.id = original.id;
   result.name = original.name;
   result.kind = SceneObject::Kind::Volume;
   result.visible = original.visible;
   result.operation = original.operation;
   result.transform = original.transform;
   for (const auto& modifier : original.modifiers)
   {
      const NodeType* type = library.find(modifier.type_id);
      if ((type != nullptr) && type->parent_space)
      {
         result.modifiers.push_back(modifier);
      }
   }
   if (const auto* shape = firstShape(original))
   {
      result.material = shape->material;
   }
   result.volume = std::move(volume);
   return result;
}

void commitStroke(SceneObject& object, const VoxelVolume& before, std::shared_ptr<const VoxelVolume> after)
{
   const glm::ivec3 shift = brickShift(before, *after);
   const glm::ivec3 count = after->brickCount();
   sculptlayers::recordStroke(object.sculpt_layers, object.volume, before, std::move(after));
   if (count != before.brickCount())
   {
      if (object.sculpt_mask.matches(before))
      {
         object.sculpt_mask = object.sculpt_mask.shifted(shift, count);
      }
      if (object.sculpt_paint.matches(before))
      {
         object.sculpt_paint = object.sculpt_paint.shifted(shift, count);
      }
   }
}

void resampleObject(SceneObject& object, float cell_size)
{
   const auto before = object.volume;
   sculptlayers::resample(object.sculpt_layers, object.volume, cell_size);
   object.sculpt_mask = resampledGrid(object.sculpt_mask, *before, *object.volume);
   object.sculpt_paint = resampledGrid(object.sculpt_paint, *before, *object.volume);
}

std::shared_ptr<const VoxelVolume> resampled(const VoxelVolume& volume, float cell_size)
{
   const GridPlacement placement = gridAround({volume.boxMin(), volume.boxMax()}, cell_size);
   // the old grid already has its sculpting room; the new one only needs to cover it
   const glm::vec3 extent = volume.boxMax() - volume.boxMin();
   const glm::ivec3 size = glm::min(roundUpToBricks(glm::ivec3(glm::ceil(extent / placement.cell_size)) + 1), placement.size);
   const glm::vec3 origin = (volume.boxMin() + volume.boxMax()) * 0.5f - glm::vec3(size - 1) * (placement.cell_size * 0.5f);
   std::vector<float> values(static_cast<std::size_t>(size.x) * size.y * size.z);
   std::size_t i = 0;
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            values[i++] = volume.sample(origin + glm::vec3(x, y, z) * placement.cell_size);
         }
      }
   }
   return std::make_shared<const VoxelVolume>(makeVoxelVolume(size, origin, placement.cell_size, values));
}

std::shared_ptr<const VoxelVolume> repairedBox(const VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& last, int passes)
{
   const glm::ivec3 lo = glm::max(first - passes, glm::ivec3(0));
   const glm::ivec3 hi = glm::min(last + passes, volume.size - 1);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return std::make_shared<VoxelVolume>(volume);
   }
   Block block = readBlock(volume, lo, hi);
   const glm::vec3 center = glm::vec3(lo + hi) * 0.5f;
   repair(block, volume.cell_size, {center}, 0.5f * glm::length(glm::vec3(hi - lo)) + 1.0f, passes);
   return withBlock(volume, block);
}

std::shared_ptr<const VoxelVolume> grownToCover(const std::shared_ptr<const VoxelVolume>& volume, const glm::vec3& lo, const glm::vec3& hi)
{
   const int brick = VoxelVolume::brick_size;
   const float cell = volume->cell_size;
   const glm::ivec3 need_lo = glm::ivec3(glm::floor((lo - volume->origin) / cell));
   const glm::ivec3 need_hi = glm::ivec3(glm::ceil((hi - volume->origin) / cell));
   glm::ivec3 add_lo = (glm::max(-need_lo, glm::ivec3(0)) + brick - 1) / brick;
   glm::ivec3 add_hi = (glm::max(need_hi - (volume->size - 1), glm::ivec3(0)) + brick - 1) / brick;
   const glm::ivec3 old_count = volume->brickCount();
   for (int axis = 0; axis < 3; ++axis)
   {
      // a grid at its largest size stays as it is along that axis; the brush is clipped there
      const int room = max_grid_samples / brick - old_count[axis];
      add_lo[axis] = std::min(add_lo[axis], std::max(room, 0));
      add_hi[axis] = std::min(add_hi[axis], std::max(room - add_lo[axis], 0));
   }
   if ((add_lo == glm::ivec3(0)) && (add_hi == glm::ivec3(0)))
   {
      return volume;
   }
   auto grown = std::make_shared<VoxelVolume>();
   grown->size = volume->size + (add_lo + add_hi) * brick;
   grown->origin = volume->origin - glm::vec3(add_lo * brick) * cell;
   grown->cell_size = cell;
   grown->revision = nextVoxelRevision();
   grown->inside = volume->inside;
   const glm::ivec3 count = grown->brickCount();
   grown->bricks.resize(static_cast<std::size_t>(count.x) * count.y * count.z);
   forEachSlice(
      0,
      count.z - 1,
      [&](int bz)
      {
         for (int by = 0; by < count.y; ++by)
         {
            for (int bx = 0; bx < count.x; ++bx)
            {
               const glm::ivec3 old_brick = glm::ivec3(bx, by, bz) - add_lo;
               auto& target = grown->bricks[static_cast<std::size_t>(bx + count.x * (by + count.y * bz))];
               if (glm::all(glm::greaterThanEqual(old_brick, glm::ivec3(0))) && glm::all(glm::lessThan(old_brick, old_count)))
               {
                  target = volume->bricks[static_cast<std::size_t>(old_brick.x + old_count.x * (old_brick.y + old_count.y * old_brick.z))];
                  continue;
               }
               auto data = std::make_shared<VoxelVolume::Brick>();
               for (int z = 0; z < brick; ++z)
               {
                  for (int y = 0; y < brick; ++y)
                  {
                     for (int x = 0; x < brick; ++x)
                     {
                        const glm::ivec3 sample = glm::ivec3(bx, by, bz) * brick + glm::ivec3(x, y, z);
                        (*data)[static_cast<std::size_t>(x + brick * (y + brick * z))] =
                           volume->sample(grown->origin + glm::vec3(sample) * cell);
                     }
                  }
               }
               target = std::move(data);
            }
         }
      }
   );
   return grown;
}
std::shared_ptr<const VoxelVolume> boundedBySurface(const std::shared_ptr<const VoxelVolume>& volume)
{
   constexpr float far = std::numeric_limits<float>::max();
   std::vector<float> values = volume->distances();
   std::vector<bool> changed(values.size(), false);
   bool any = false;
   // first the outside samples against the inside ones, then the other way round
   for (const bool outside : {true, false})
   {
      std::vector<float> squared(values.size());
      for (std::size_t i = 0; i < values.size(); ++i)
      {
         squared[i] = ((values[i] < 0.0f) == outside) ? 0.0f : far;
      }
      squaredDistances(squared, volume->size);
      for (std::size_t i = 0; i < values.size(); ++i)
      {
         if (((values[i] >= 0.0f) != outside) || (squared[i] >= far))
         {
            continue;
         }
         // the surface crosses the line to that sample, so it is no farther away than the sample
         const float bound = std::sqrt(squared[i]) * volume->cell_size;
         if (std::abs(values[i]) > bound)
         {
            values[i] = outside ? bound : -bound;
            changed[i] = true;
            any = true;
         }
      }
   }
   if (!any)
   {
      return volume;
   }
   auto result = std::make_shared<VoxelVolume>(*volume);
   result->revision = nextVoxelRevision();
   constexpr int brick = VoxelVolume::brick_size;
   const glm::ivec3 count = volume->brickCount();
   forEachSlice(
      0,
      count.z - 1,
      [&](int bz)
      {
         for (int by = 0; by < count.y; ++by)
         {
            for (int bx = 0; bx < count.x; ++bx)
            {
               std::shared_ptr<VoxelVolume::Brick> data;
               for (int z = 0; z < brick; ++z)
               {
                  for (int y = 0; y < brick; ++y)
                  {
                     for (int x = 0; x < brick; ++x)
                     {
                        const glm::ivec3 sample = glm::ivec3(bx, by, bz) * brick + glm::ivec3(x, y, z);
                        const std::size_t i =
                           static_cast<std::size_t>(sample.x) +
                           static_cast<std::size_t>(volume->size.x) * (sample.y + static_cast<std::size_t>(volume->size.y) * sample.z);
                        if (!changed[i])
                        {
                           continue;
                        }
                        const auto index = static_cast<std::size_t>(bx + count.x * (by + count.y * bz));
                        if (!data)
                        {
                           data = std::make_shared<VoxelVolume::Brick>(*volume->bricks[index]);
                           result->bricks[index] = data;
                        }
                        (*data)[static_cast<std::size_t>(x + brick * (y + brick * z))] = values[i];
                     }
                  }
               }
            }
         }
      }
   );
   return result;
}
}  // namespace sculpt
