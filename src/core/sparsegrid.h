#ifndef SPARSEGRID_H
#define SPARSEGRID_H

#include <array>
#include <glm/common.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <vector>

#include "core/voxelvolume.h"

/// \brief values per sample of a sculpt object's grid that most samples leave at their default (a layer's change, a
/// mask, painted colour).
///
/// The grid has the same bricks as the object's volume, so sample (x, y, z) of the one is sample (x, y, z) of the
/// other. A missing brick holds the default value everywhere, so an untouched grid costs a pointer per brick. Like
/// volumes, bricks are shared between copies and never changed in place, so undo snapshots stay cheap.
template <typename T>
struct SparseGrid
{
   using Brick = std::array<T, VoxelVolume::brick_samples>;  //!< x fastest, then y, then z

   glm::ivec3 brick_count{0};
   std::vector<std::shared_ptr<const Brick>> bricks;  //!< brick x fastest, then y, then z; null: every value is T{}

   bool operator==(const SparseGrid&) const = default;  //!< the same bricks, not just the same values

   /// \brief returns an empty grid with the bricks of this volume.
   static SparseGrid matching(const VoxelVolume& volume)
   {
      SparseGrid grid;
      grid.brick_count = volume.brickCount();
      grid.bricks.resize(static_cast<std::size_t>(grid.brick_count.x) * grid.brick_count.y * grid.brick_count.z);
      return grid;
   }

   /// \brief true when the grid has the bricks of this volume.
   bool matches(const VoxelVolume& volume) const
   {
      return brick_count == volume.brickCount();
   }

   /// \brief true when no brick holds a value.
   bool empty() const
   {
      for (const auto& brick : bricks)
      {
         if (brick)
         {
            return false;
         }
      }
      return true;
   }

   /// \brief returns the value at a sample index; indices outside the grid give the default.
   T at(const glm::ivec3& index) const
   {
      constexpr int size = VoxelVolume::brick_size;
      const glm::ivec3 brick = index / size;
      if ((index.x < 0) || (index.y < 0) || (index.z < 0) || (brick.x >= brick_count.x) || (brick.y >= brick_count.y) ||
          (brick.z >= brick_count.z))
      {
         return T{};
      }
      const auto& data = bricks[static_cast<std::size_t>(brick.x + brick_count.x * (brick.y + brick_count.y * brick.z))];
      if (!data)
      {
         return T{};
      }
      const glm::ivec3 local = index - brick * size;
      return (*data)[static_cast<std::size_t>(local.x + size * (local.y + size * local.z))];
   }

   /// \brief returns the grid moved onto a larger (or shifted) set of bricks: brick b of this grid becomes brick
   /// b + shift of the result; bricks that fall outside are dropped, new ones are empty.
   SparseGrid shifted(const glm::ivec3& shift, const glm::ivec3& new_brick_count) const
   {
      SparseGrid result;
      result.brick_count = new_brick_count;
      result.bricks.resize(static_cast<std::size_t>(new_brick_count.x) * new_brick_count.y * new_brick_count.z);
      for (int z = 0; z < brick_count.z; ++z)
      {
         for (int y = 0; y < brick_count.y; ++y)
         {
            for (int x = 0; x < brick_count.x; ++x)
            {
               const glm::ivec3 to = glm::ivec3(x, y, z) + shift;
               if ((to.x < 0) || (to.y < 0) || (to.z < 0) || (to.x >= new_brick_count.x) || (to.y >= new_brick_count.y) ||
                   (to.z >= new_brick_count.z))
               {
                  continue;
               }
               result.bricks[static_cast<std::size_t>(to.x + new_brick_count.x * (to.y + new_brick_count.y * to.z))] =
                  bricks[static_cast<std::size_t>(x + brick_count.x * (y + brick_count.y * z))];
            }
         }
      }
      return result;
   }
};

/// \brief returns the grid moved from one volume's grid onto another's that covers the same space with another cell
/// size (Detail changed): each new sample takes the value of the nearest old one.
template <typename T>
SparseGrid<T> resampledGrid(const SparseGrid<T>& grid, const VoxelVolume& from, const VoxelVolume& to)
{
   SparseGrid<T> result = SparseGrid<T>::matching(to);
   if (!grid.matches(from) || grid.empty())
   {
      return result;
   }
   constexpr int size = VoxelVolume::brick_size;
   const glm::ivec3 count = to.brickCount();
   for (std::size_t index = 0; index < result.bricks.size(); ++index)
   {
      const auto b = static_cast<int>(index);
      const glm::ivec3 base = glm::ivec3(b % count.x, (b / count.x) % count.y, b / (count.x * count.y)) * size;
      auto data = std::make_shared<typename SparseGrid<T>::Brick>();
      bool any = false;
      for (int z = 0; z < size; ++z)
      {
         for (int y = 0; y < size; ++y)
         {
            for (int x = 0; x < size; ++x)
            {
               const glm::vec3 point = to.origin + glm::vec3(base + glm::ivec3(x, y, z)) * to.cell_size;
               const T value = grid.at(glm::ivec3(glm::round((point - from.origin) / from.cell_size)));
               (*data)[static_cast<std::size_t>(x + size * (y + size * z))] = value;
               any = any || (value != T{});
            }
         }
      }
      if (any)
      {
         result.bricks[index] = std::move(data);
      }
   }
   return result;
}

/// \brief returns how many bricks the grid of one volume lies inside the grid of another along each axis: brick b of
/// from is brick b + offset of to. Both grids must share their cell size and be placed on the same brick raster.
inline glm::ivec3 brickShift(const VoxelVolume& from, const VoxelVolume& to)
{
   const glm::vec3 cells = (from.origin - to.origin) / to.cell_size / static_cast<float>(VoxelVolume::brick_size);
   return glm::ivec3(glm::round(cells));
}

#endif  // SPARSEGRID_H
