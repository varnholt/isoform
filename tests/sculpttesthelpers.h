#ifndef SCULPTTESTHELPERS_H
#define SCULPTTESTHELPERS_H

#include <glm/geometric.hpp>
#include <memory>
#include <vector>

#include "core/voxelvolume.h"

/// \brief a ball of this radius around the origin, sampled like Convert to sculpt does: size samples along each axis,
/// cell millimetres apart, centred on the origin.
inline std::shared_ptr<const VoxelVolume> sampledBall(float radius, int size, float cell)
{
   const glm::ivec3 samples(size);
   const glm::vec3 origin(-0.5f * static_cast<float>(size) * cell);
   std::vector<float> values(static_cast<std::size_t>(size) * size * size);
   std::size_t i = 0;
   for (int z = 0; z < size; ++z)
   {
      for (int y = 0; y < size; ++y)
      {
         for (int x = 0; x < size; ++x)
         {
            values[i++] = glm::length(origin + glm::vec3(x, y, z) * cell) - radius;
         }
      }
   }
   return std::make_shared<const VoxelVolume>(makeVoxelVolume(samples, origin, cell, values));
}

#endif  // SCULPTTESTHELPERS_H
