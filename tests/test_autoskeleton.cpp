#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/geometric.hpp>

#include "check.h"
#include "core/autoskeleton.h"

namespace
{
float capsule(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, float radius)
{
   const glm::vec3 pa = p - a;
   const glm::vec3 ba = b - a;
   const float t = std::clamp(glm::dot(pa, ba) / glm::dot(ba, ba), 0.0f, 1.0f);
   return glm::length(pa - t * ba) - radius;
}

VoxelVolume sampled(const std::function<float(const glm::vec3&)>& sdf, const glm::vec3& low, const glm::vec3& high, float cell)
{
   const glm::ivec3 size = roundUpToBricks(glm::ivec3(glm::ceil((high - low) / cell)) + 1);
   std::vector<float> values;
   values.reserve(static_cast<std::size_t>(size.x) * size.y * size.z);
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            values.push_back(sdf(low + cell * glm::vec3(x, y, z)));
         }
      }
   }
   return makeVoxelVolume(size, low, cell, values);
}
}  // namespace

TEST_CASE(autoSkeletonFindsTheLimbsOfABranchingShape)
{
   // a body with an arm and a leg: one thick capsule, a thin one off its end and another off its side
   const auto body = [](const glm::vec3& p)
   {
      const float trunk = capsule(p, {0, 0, 0}, {0, 0, 40}, 10);
      const float arm = capsule(p, {0, 0, 40}, {35, 0, 55}, 4);
      const float leg = capsule(p, {0, 0, 0}, {-30, 0, -20}, 5);
      return std::min({trunk, arm, leg});
   };
   const VoxelVolume volume = sampled(body, {-45, -15, -35}, {45, 15, 70}, 1.0f);
   const auto result = autoskeleton::fit(volume);

   // a handful of balls, not one per sample: straight limbs need only their two ends
   CHECK(result.balls.size() >= 4);
   CHECK(result.balls.size() <= 12);
   CHECK(result.disconnected_parts == 0);
   // the root is the thickest ball, in the trunk
   CHECK(std::abs(result.balls.front().radius - 10.0f) < 1.5f);
   // the tips of the arm and the leg are reached
   const auto reaches = [&](const glm::vec3& tip)
   {
      for (const auto& ball : result.balls)
      {
         if (glm::distance(ball.position, tip) < 6.0f)
         {
            return true;
         }
      }
      return false;
   };
   CHECK(reaches({35, 0, 55}));
   CHECK(reaches({-30, 0, -20}));
   CHECK(result.overlap > 0.85f);
}
