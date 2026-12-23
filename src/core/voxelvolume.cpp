#include "core/voxelvolume.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>
#include <limits>

namespace
{
constexpr int brick_shift = 4;  // log2(brick_size)
constexpr int brick_mask = VoxelVolume::brick_size - 1;
static_assert((1 << brick_shift) == VoxelVolume::brick_size);
constexpr float normal_step_cells = 0.5f;  // the normal is measured over half a cell on each side

std::atomic<uint64_t> revision_counter{0};
}  // namespace

glm::ivec3 VoxelVolume::brickCount() const
{
   return size / brick_size;
}

float VoxelVolume::at(const glm::ivec3& index) const
{
   const glm::ivec3 clamped = glm::clamp(index, glm::ivec3(0), size - 1);
   const glm::ivec3 brick = clamped >> brick_shift;
   const glm::ivec3 local = clamped & brick_mask;
   const glm::ivec3 count = brickCount();
   const auto& data = bricks[static_cast<std::size_t>(brick.x + count.x * (brick.y + count.y * brick.z))];
   return (*data)[static_cast<std::size_t>(local.x + brick_size * (local.y + brick_size * local.z))];
}

float VoxelVolume::sample(const glm::vec3& point) const
{
   if (bricks.empty())
   {
      return 1e9f;
   }
   const glm::vec3 clamped = glm::clamp(point, boxMin(), boxMax());
   const glm::vec3 grid = (clamped - origin) / cell_size;
   const glm::ivec3 base = glm::min(glm::ivec3(glm::floor(grid)), size - 2);
   const glm::vec3 t = grid - glm::vec3(base);
   const auto value = [&](int x, int y, int z) { return at(base + glm::ivec3(x, y, z)); };
   const float x00 = glm::mix(value(0, 0, 0), value(1, 0, 0), t.x);
   const float x10 = glm::mix(value(0, 1, 0), value(1, 1, 0), t.x);
   const float x01 = glm::mix(value(0, 0, 1), value(1, 0, 1), t.x);
   const float x11 = glm::mix(value(0, 1, 1), value(1, 1, 1), t.x);
   const float within = glm::mix(glm::mix(x00, x10, t.y), glm::mix(x01, x11, t.y), t.z);
   return within + glm::length(point - clamped);
}

glm::vec3 VoxelVolume::normal(const glm::vec3& point) const
{
   const float step = cell_size * normal_step_cells;
   const glm::vec3 gradient{
      sample(point + glm::vec3(step, 0, 0)) - sample(point - glm::vec3(step, 0, 0)),
      sample(point + glm::vec3(0, step, 0)) - sample(point - glm::vec3(0, step, 0)),
      sample(point + glm::vec3(0, 0, step)) - sample(point - glm::vec3(0, 0, step)),
   };
   const float length = glm::length(gradient);
   return (length > 0.0f) ? gradient / length : glm::vec3(0.0f, 0.0f, 1.0f);
}

glm::vec3 VoxelVolume::boxMin() const
{
   return origin;
}

glm::vec3 VoxelVolume::boxMax() const
{
   return origin + glm::vec3(size - 1) * cell_size;
}

std::vector<float> VoxelVolume::distances() const
{
   std::vector<float> values(static_cast<std::size_t>(size.x) * size.y * size.z);
   const glm::ivec3 count = brickCount();
   for (int bz = 0; bz < count.z; ++bz)
   {
      for (int by = 0; by < count.y; ++by)
      {
         for (int bx = 0; bx < count.x; ++bx)
         {
            const Brick& brick = *bricks[static_cast<std::size_t>(bx + count.x * (by + count.y * bz))];
            for (int z = 0; z < brick_size; ++z)
            {
               for (int y = 0; y < brick_size; ++y)
               {
                  const auto row = static_cast<std::size_t>(
                     bx * brick_size + size.x * ((by * brick_size + y) + static_cast<std::size_t>(size.y) * (bz * brick_size + z))
                  );
                  std::copy_n(
                     brick.begin() + brick_size * (y + brick_size * z), brick_size, values.begin() + static_cast<std::ptrdiff_t>(row)
                  );
               }
            }
         }
      }
   }
   return values;
}

uint64_t nextVoxelRevision()
{
   return ++revision_counter;
}

glm::ivec3 roundUpToBricks(const glm::ivec3& samples)
{
   const glm::ivec3 bricks = (glm::max(samples, glm::ivec3(1)) + (VoxelVolume::brick_size - 1)) / VoxelVolume::brick_size;
   return bricks * VoxelVolume::brick_size;
}

void includeInside(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, const float* values)
{
   glm::ivec3 first(std::numeric_limits<int>::max());
   glm::ivec3 last(std::numeric_limits<int>::min());
   const glm::ivec3 size = hi - lo + 1;
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         const float* row = values + static_cast<std::size_t>(size.x) * (y + static_cast<std::size_t>(size.y) * z);
         for (int x = 0; x < size.x; ++x)
         {
            if (row[x] <= 0.0f)
            {
               first = glm::min(first, glm::ivec3(x, y, z));
               last = glm::max(last, glm::ivec3(x, y, z));
            }
         }
      }
   }
   if (glm::any(glm::greaterThan(first, last)))
   {
      return;  // nothing inside; adding lo to the empty markers would overflow
   }
   includeInsideSamples(volume, lo + first, lo + last);
}

void includeInsideSamples(VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& last)
{
   if (glm::any(glm::greaterThan(first, last)))
   {
      return;
   }
   const glm::vec3 low = volume.origin + glm::vec3(first - 1) * volume.cell_size;
   const glm::vec3 high = volume.origin + glm::vec3(last + 1) * volume.cell_size;
   const bool empty = glm::any(glm::greaterThan(volume.inside.min, volume.inside.max));
   volume.inside.min = empty ? low : glm::min(volume.inside.min, low);
   volume.inside.max = empty ? high : glm::max(volume.inside.max, high);
}

VoxelVolume makeVoxelVolume(const glm::ivec3& size, const glm::vec3& origin, float cell_size, const std::vector<float>& distances)
{
   VoxelVolume volume;
   volume.size = size;
   volume.origin = origin;
   volume.cell_size = cell_size;
   volume.revision = nextVoxelRevision();
   const glm::ivec3 count = volume.brickCount();
   volume.bricks.reserve(static_cast<std::size_t>(count.x) * count.y * count.z);
   for (int bz = 0; bz < count.z; ++bz)
   {
      for (int by = 0; by < count.y; ++by)
      {
         for (int bx = 0; bx < count.x; ++bx)
         {
            auto brick = std::make_shared<VoxelVolume::Brick>();
            for (int z = 0; z < VoxelVolume::brick_size; ++z)
            {
               for (int y = 0; y < VoxelVolume::brick_size; ++y)
               {
                  const auto row = static_cast<std::size_t>(
                     bx * VoxelVolume::brick_size +
                     size.x * ((by * VoxelVolume::brick_size + y) + static_cast<std::size_t>(size.y) * (bz * VoxelVolume::brick_size + z))
                  );
                  std::copy_n(
                     distances.begin() + static_cast<std::ptrdiff_t>(row),
                     VoxelVolume::brick_size,
                     brick->begin() + VoxelVolume::brick_size * (y + VoxelVolume::brick_size * z)
                  );
               }
            }
            volume.bricks.push_back(std::move(brick));
         }
      }
   }
   includeInside(volume, glm::ivec3(0), size - 1, distances.data());
   return volume;
}
