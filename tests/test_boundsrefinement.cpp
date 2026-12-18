#include <functional>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include "check.h"
#include "core/boundsrefinement.h"

namespace
{
constexpr float search_half_extent_mm = 1000.0f;
// the box may be this much looser than the shape: refining stops at about 1.5 per cent of its size
constexpr float slack_share = 0.05f;

/// refines like the GPU would, with distances worked out here
std::optional<Bounds> refine(const std::function<float(const glm::vec3&)>& distance)
{
   BoundsRefinement refinement({glm::vec3(-search_half_extent_mm), glm::vec3(search_half_extent_mm)});
   std::vector<float> distances;
   while (!refinement.isDone())
   {
      const auto split = refinement.split();
      distances.clear();
      for (const auto& cell : refinement.cells())
      {
         const auto size = cell.size / static_cast<float>(split);
         for (auto z = 0; z < split; ++z)
         {
            for (auto y = 0; y < split; ++y)
            {
               for (auto x = 0; x < split; ++x)
               {
                  distances.push_back(distance(cell.centre - glm::vec3(0.5f * cell.size) + (glm::vec3(x, y, z) + 0.5f) * size));
               }
            }
         }
      }
      refinement.feed(distances);
   }
   return refinement.result();
}
}  // namespace

TEST_CASE(bounds_refinement_holds_a_sphere_tightly)
{
   const glm::vec3 centre{100.0f, -50.0f, 20.0f};
   const auto radius = 30.0f;
   const auto box = refine([&](const glm::vec3& p) { return glm::length(p - centre) - radius; });
   CHECK(box.has_value());
   if (!box)
   {
      return;
   }
   const auto slack = glm::vec3(slack_share * 2.0f * radius);
   CHECK(glm::all(glm::lessThanEqual(box->min, centre - radius)));
   CHECK(glm::all(glm::greaterThanEqual(box->max, centre + radius)));
   CHECK(glm::all(glm::greaterThanEqual(box->min, centre - radius - slack)));
   CHECK(glm::all(glm::lessThanEqual(box->max, centre + radius + slack)));
}

TEST_CASE(bounds_refinement_finds_nothing_in_empty_space)
{
   CHECK(!refine([](const glm::vec3&) { return 1.0e6f; }).has_value());
}
