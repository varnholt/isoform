#include "core/quadband.h"
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

std::expected<std::vector<PolygonFace>, std::string> planarQuadBand(
   std::span<const glm::vec3> positions,
   std::span<const uint32_t> outer,
   std::span<const uint32_t> inner,
   size_t triangleBudget
)
{
   const size_t count = outer.size();
   // Bound the quadratic correspondence search on imported contours.
   if (count < 3 || count > 512 || inner.size() != count)
   {
      return std::unexpected("Expected matching loops of 3 to 512 vertices");
   }
   if (count > triangleBudget / 2)
   {
      return std::unexpected("Insufficient triangles for a closed strip");
   }
   for (auto loop : {outer, inner})
   {
      for (auto id : loop)
      {
         if (id >= positions.size() || !std::isfinite(glm::length(glm::dvec3(positions[id]))))
         {
            return std::unexpected("Invalid boundary vertex");
         }
      }
   }

   using V = glm::dvec3;
   const V origin(positions[outer.front()]);
   auto point = [&](uint32_t id) { return V(positions[id]) - origin; };
   auto areaVector = [&](std::span<const uint32_t> loop)
   {
      V sum(0);
      for (size_t i = 0; i < count; ++i)
      {
         sum += glm::cross(point(loop[i]), point(loop[(i + 1) % count]));
      }
      return sum;
   };
   double scale = 0;
   for (auto id : outer)
   {
      scale = std::max(scale, glm::length(point(id)));
   }
   const double eps = scale * 1.e-6;
   auto normal = areaVector(outer);
   if (!(glm::length(normal) > eps * scale))
   {
      return std::unexpected("Degenerate outer boundary");
   }
   normal = glm::normalize(normal);
   const bool reverse = glm::dot(areaVector(inner), normal) < 0;
   auto inside = [&](V a, V b, V p) { return glm::dot(normal, glm::cross(b - a, p - a)) > eps * glm::length(b - a); };
   // Test every vertex against each supporting line. Local turns alone
   // would admit self-crossing star polygons.
   for (size_t i = 0; i < count; ++i)
   {
      const auto j = (i + 1) % count;
      const auto a = point(outer[i]), b = point(outer[j]);
      const auto c = point(inner[i]), d = point(inner[j]);
      if (std::abs(glm::dot(normal, a)) > eps || std::abs(glm::dot(normal, c)) > eps)
      {
         return std::unexpected("Nonplanar boundary");
      }
      for (size_t k = 0; k < count; ++k)
      {
         if (!inside(a, b, point(inner[k])))
         {
            return std::unexpected("Hole must be strictly inside the outer loop");
         }
         if (k != i && k != j && (!inside(a, b, point(outer[k])) || !inside(reverse ? d : c, reverse ? c : d, point(inner[k]))))
         {
            return std::unexpected("Expected simple strictly convex loops");
         }
      }
   }

   // One cyclic offset for the entire strip. Minimize the worst corner
   // error first, then the total squared length of the connecting edges.
   double bestSkew = 1, bestLength = INFINITY;
   std::vector<PolygonFace> result, trial;
   trial.reserve(count);
   for (size_t offset = 0; offset < count; ++offset)
   {
      auto hole = [&](size_t i) { return inner[(offset + (reverse ? count - i : i)) % count]; };
      trial.clear();
      double skew = 0, length = 0;
      for (size_t i = 0; i < count; ++i)
      {
         const auto j = (i + 1) % count;
         const PolygonFace face{{outer[i], outer[j], hole(j), hole(i)}};
         const auto& ids = face.corners;
         const auto span = point(ids[3]) - point(ids[0]);
         length += glm::dot(span, span);
         for (size_t k = 0; k < 4; ++k)
         {
            const auto a = point(ids[k]), b = point(ids[(k + 1) % 4]), c = point(ids[(k + 2) % 4]);
            if (!inside(a, b, c))
            {
               skew = 1;
               break;
            }
            skew = std::max(skew, std::abs(glm::dot(glm::normalize(a - b), glm::normalize(c - b))));
         }
         if (skew >= 1 || skew > bestSkew)
         {
            break;
         }
         trial.push_back(face);
      }
      if (trial.size() == count && (skew < bestSkew || length < bestLength))
      {
         bestSkew = skew;
         bestLength = length;
         result = trial;
      }
   }
   if (result.empty())
   {
      return std::unexpected("No convex strip fits the boundaries");
   }
   return result;
}
