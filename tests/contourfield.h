#ifndef CONTOURFIELD_H
#define CONTOURFIELD_H

#include <functional>
#include <glm/vec3.hpp>
#include "core/dualcontouring.h"

/// what the GPU does for the editor: the exact crossing by bisection, the normal from the field's gradient
inline Mesh contourField(const DistanceGrid& grid, const std::function<float(const glm::vec3&)>& sdf)
{
   const auto edges = dualcontouring::crossingEdges(grid);
   std::vector<dualcontouring::Crossing> crossings;
   for (const auto& edge : edges)
   {
      glm::vec3 inside = (edge.from_value < 0.0f) ? edge.from : edge.to;
      glm::vec3 outside = (edge.from_value < 0.0f) ? edge.to : edge.from;
      for (int i = 0; i < 30; ++i)
      {
         const glm::vec3 middle = 0.5f * (inside + outside);
         (sdf(middle) < 0.0f ? inside : outside) = middle;
      }
      dualcontouring::Crossing crossing;
      crossing.position = 0.5f * (inside + outside);
      constexpr float h = 1e-3f;
      const auto& p = crossing.position;
      crossing.normal = glm::vec3(
         sdf(p + glm::vec3(h, 0, 0)) - sdf(p - glm::vec3(h, 0, 0)),
         sdf(p + glm::vec3(0, h, 0)) - sdf(p - glm::vec3(0, h, 0)),
         sdf(p + glm::vec3(0, 0, h)) - sdf(p - glm::vec3(0, 0, h))
      );
      crossings.push_back(crossing);
   }
   return dualcontouring::contour(grid, edges, crossings);
}

#endif  // CONTOURFIELD_H
