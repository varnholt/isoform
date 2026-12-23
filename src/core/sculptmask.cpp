#include "core/sculptmask.h"

#include <algorithm>
#include <cmath>
#include <execution>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <numeric>
#include <utility>
#include <vector>

namespace sculptmask
{
namespace
{
constexpr int brick = VoxelVolume::brick_size;
constexpr float full = 255.0f;
// whole-mask functions fill the bricks that hold a sample this many cells or less from the surface
constexpr float surface_band_cells = static_cast<float>(VoxelVolume::brick_size);
// curvature is measured over this many cells either side, and only at samples this close to the surface
constexpr float curvature_step_cells = 2.0f;
constexpr float curvature_band_cells = 2.0f;
// a hollow or edge counts fully from this curvature on, in 1 / cells (a groove 5 cells wide), and not at all below the
// first value
constexpr float cavity_from = 0.03f;
constexpr float cavity_full = 0.2f;
constexpr float edge_from = 0.05f;
constexpr float edge_full = 0.25f;
// the surface counts as facing a direction from this cosine on, and fully from the second
constexpr float facing_from = 0.3f;
constexpr float facing_full = 0.7f;

glm::ivec3 brickPosition(const glm::ivec3& count, std::size_t index)
{
   const auto b = static_cast<int>(index);
   return {b % count.x, (b / count.x) % count.y, b / (count.x * count.y)};
}

std::size_t sampleOffset(const glm::ivec3& local)
{
   return static_cast<std::size_t>(local.x + brick * (local.y + brick * local.z));
}

/// \brief true when one of the brick's samples lies within the band around the surface.
bool nearSurface(const VoxelVolume& volume, std::size_t index)
{
   const float band = surface_band_cells * volume.cell_size;
   const auto& values = *volume.bricks[index];
   return std::any_of(values.begin(), values.end(), [band](float value) { return std::abs(value) < band; });
}

/// \brief fills every brick near the surface (and every brick the old mask holds, when given) with value(sample, old
/// value), spread over the processor's cores; bricks that end up all zero stay empty.
template <typename Value>
Mask filled(const VoxelVolume& volume, const Mask* old, const Value& value)
{
   Mask result = Mask::matching(volume);
   std::vector<std::size_t> indices(volume.bricks.size());
   std::iota(indices.begin(), indices.end(), std::size_t{0});
   const glm::ivec3 count = volume.brickCount();
   std::for_each(
      std::execution::par,
      indices.begin(),
      indices.end(),
      [&](std::size_t index)
      {
         const bool held = (old != nullptr) && old->matches(volume) && old->bricks[index];
         if (!held && !nearSurface(volume, index))
         {
            return;
         }
         auto data = std::make_shared<Mask::Brick>();
         bool any = false;
         const glm::ivec3 base = brickPosition(count, index) * brick;
         for (int z = 0; z < brick; ++z)
         {
            for (int y = 0; y < brick; ++y)
            {
               for (int x = 0; x < brick; ++x)
               {
                  const glm::ivec3 sample = base + glm::ivec3(x, y, z);
                  const std::uint8_t before = held ? (*old->bricks[index])[sampleOffset({x, y, z})] : std::uint8_t{0};
                  const float result_value = std::clamp(value(sample, static_cast<float>(before)), 0.0f, full);
                  const auto stored = static_cast<std::uint8_t>(std::lround(result_value));
                  (*data)[sampleOffset({x, y, z})] = stored;
                  any = any || (stored != 0);
               }
            }
         }
         if (any)
         {
            result.bricks[index] = std::move(data);
         }
      }
   );
   return result;
}

float smoothstep(float from, float to, float value)
{
   const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
   return t * t * (3.0f - 2.0f * t);
}

/// \brief returns the surface's curvature at a sample in 1 / cells: above 0 where it bulges, below 0 in hollows; 0 away
/// from the surface.
float curvature(const VoxelVolume& volume, const glm::ivec3& sample)
{
   const float cell = volume.cell_size;
   const float here = volume.at(sample);
   if (std::abs(here) > curvature_band_cells * cell)
   {
      return 0.0f;
   }
   const glm::vec3 point = volume.origin + glm::vec3(sample) * cell;
   const float step = curvature_step_cells * cell;
   float laplacian = 0.0f;
   for (int axis = 0; axis < 3; ++axis)
   {
      glm::vec3 offset(0.0f);
      offset[axis] = step;
      laplacian += volume.sample(point + offset) + volume.sample(point - offset) - 2.0f * here;
   }
   // the Laplacian of a distance field is twice the mean curvature; in 1 / mm, times the cell for 1 / cells
   return 0.5f * laplacian / (step * step) * cell;
}

/// \brief true when the sample lies close enough to the surface for a whole-mask function to mark it.
bool onSurface(const VoxelVolume& volume, const glm::ivec3& sample)
{
   return std::abs(volume.at(sample)) <= curvature_band_cells * volume.cell_size;
}

/// \brief paints one dab without mirroring.
void paintDab(Mask& mask, const VoxelVolume& volume, const sculpt::BrushSettings& settings, const glm::vec3& center)
{
   const float radius = std::max(settings.radius_mm, 1e-3f);
   const float cell = volume.cell_size;
   const glm::ivec3 lo = glm::max(glm::ivec3(glm::floor((center - radius - volume.origin) / cell)), glm::ivec3(0));
   const glm::ivec3 hi = glm::min(glm::ivec3(glm::ceil((center + radius - volume.origin) / cell)), volume.size - 1);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return;
   }
   const float strength = std::clamp(settings.strength, 0.0f, 1.0f);
   const glm::ivec3 count = volume.brickCount();
   const glm::ivec3 first = lo / brick;
   const glm::ivec3 last = hi / brick;
   for (int bz = first.z; bz <= last.z; ++bz)
   {
      for (int by = first.y; by <= last.y; ++by)
      {
         for (int bx = first.x; bx <= last.x; ++bx)
         {
            const auto index = static_cast<std::size_t>(bx + count.x * (by + count.y * bz));
            auto data = mask.bricks[index] ? std::make_shared<Mask::Brick>(*mask.bricks[index]) : std::make_shared<Mask::Brick>();
            if (!mask.bricks[index])
            {
               data->fill(0);
            }
            bool any = false;
            const glm::ivec3 base = glm::ivec3(bx, by, bz) * brick;
            for (int z = 0; z < brick; ++z)
            {
               for (int y = 0; y < brick; ++y)
               {
                  for (int x = 0; x < brick; ++x)
                  {
                     const glm::vec3 point = volume.origin + glm::vec3(base + glm::ivec3(x, y, z)) * cell;
                     const float weight = strength * sculpt::falloffWeight(settings.falloff, glm::length(point - center) / radius);
                     std::uint8_t& value = (*data)[sampleOffset({x, y, z})];
                     if (weight > 0.0f)
                     {
                        const float before = static_cast<float>(value);
                        const float after = settings.invert ? before * (1.0f - weight) : before + (full - before) * weight;
                        value = static_cast<std::uint8_t>(std::lround(std::clamp(after, 0.0f, full)));
                     }
                     any = any || (value != 0);
                  }
               }
            }
            mask.bricks[index] = any ? std::move(data) : nullptr;
         }
      }
   }
}
}  // namespace

Mask painted(const Mask& mask, const VoxelVolume& volume, const sculpt::BrushSettings& settings, const glm::vec3& center)
{
   Mask result = mask.matches(volume) ? mask : Mask::matching(volume);
   std::vector<glm::vec3> mirrors{glm::vec3(1.0f)};
   for (int axis = 0; axis < 3; ++axis)
   {
      if (settings.symmetry[axis])
      {
         const auto count = mirrors.size();
         for (std::size_t i = 0; i < count; ++i)
         {
            glm::vec3 mirrored = mirrors[i];
            mirrored[axis] = -mirrored[axis];
            mirrors.push_back(mirrored);
         }
      }
   }
   for (const glm::vec3& mirror : mirrors)
   {
      paintDab(result, volume, settings, center * mirror);
   }
   return result;
}

MaskStroke::MaskStroke(std::shared_ptr<const VoxelVolume> volume, const sculpt::BrushSettings& settings)
    : _volume(std::move(volume)), _settings(settings)
{
}

void MaskStroke::moveTo(Mask& mask, const glm::vec3& point)
{
   if (!_started)
   {
      _started = true;
      _last = point;
      mask = painted(mask, *_volume, _settings, point);
      return;
   }
   const float spacing = sculpt::dabSpacing(_settings);
   const glm::vec3 offset = point - _last;
   const int steps = static_cast<int>(glm::length(offset) / spacing);
   if (steps == 0)
   {
      return;
   }
   const glm::vec3 step = offset * (spacing / glm::length(offset));
   for (int i = 0; i < steps; ++i)
   {
      _last += step;
      mask = painted(mask, *_volume, _settings, _last);
   }
}

Mask inverted(const Mask& mask, const VoxelVolume& volume)
{
   return filled(volume, nullptr, [&](const glm::ivec3& sample, float) { return full - static_cast<float>(mask.at(sample)); });
}

Mask blurred(const Mask& mask, const VoxelVolume& volume)
{
   return filled(
      volume,
      &mask,
      [&](const glm::ivec3& sample, float before)
      {
         float sum = before;
         for (int axis = 0; axis < 3; ++axis)
         {
            glm::ivec3 offset(0);
            offset[axis] = 1;
            sum += static_cast<float>(mask.at(sample + offset)) + static_cast<float>(mask.at(sample - offset));
         }
         return sum / 7.0f;
      }
   );
}

Mask fromCavity(const VoxelVolume& volume)
{
   return filled(
      volume,
      nullptr,
      [&](const glm::ivec3& sample, float) { return full * smoothstep(cavity_from, cavity_full, -curvature(volume, sample)); }
   );
}

Mask fromEdges(const VoxelVolume& volume)
{
   return filled(
      volume,
      nullptr,
      [&](const glm::ivec3& sample, float) { return full * smoothstep(edge_from, edge_full, std::abs(curvature(volume, sample))); }
   );
}

Mask fromFacing(const VoxelVolume& volume, const glm::vec3& direction)
{
   const glm::vec3 towards = glm::normalize(direction);
   return filled(
      volume,
      nullptr,
      [&](const glm::ivec3& sample, float)
      {
         if (!onSurface(volume, sample))
         {
            return 0.0f;
         }
         const glm::vec3 normal = volume.normal(volume.origin + glm::vec3(sample) * volume.cell_size);
         return full * smoothstep(facing_from, facing_full, glm::dot(normal, towards));
      }
   );
}

VoxelVolume toVolume(const Mask& mask, const VoxelVolume& layout)
{
   VoxelVolume result;
   result.size = layout.size;
   result.origin = layout.origin;
   result.cell_size = layout.cell_size;
   result.revision = nextVoxelRevision();
   auto zero = std::make_shared<VoxelVolume::Brick>();
   zero->fill(0.0f);
   result.bricks.resize(layout.bricks.size(), zero);
   if (!mask.matches(layout))
   {
      return result;
   }
   for (std::size_t index = 0; index < mask.bricks.size(); ++index)
   {
      if (const auto& data = mask.bricks[index])
      {
         auto values = std::make_shared<VoxelVolume::Brick>();
         for (std::size_t i = 0; i < values->size(); ++i)
         {
            (*values)[i] = static_cast<float>((*data)[i]) / full * layout.cell_size;
         }
         result.bricks[index] = std::move(values);
      }
   }
   return result;
}

Mask fromVolume(const VoxelVolume& volume)
{
   Mask result = Mask::matching(volume);
   for (std::size_t index = 0; index < volume.bricks.size(); ++index)
   {
      auto data = std::make_shared<Mask::Brick>();
      bool any = false;
      const auto& values = *volume.bricks[index];
      for (std::size_t i = 0; i < values.size(); ++i)
      {
         const auto value = static_cast<std::uint8_t>(std::lround(std::clamp(values[i] / volume.cell_size * full, 0.0f, full)));
         (*data)[i] = value;
         any = any || (value != 0);
      }
      if (any)
      {
         result.bricks[index] = std::move(data);
      }
   }
   return result;
}
}  // namespace sculptmask
