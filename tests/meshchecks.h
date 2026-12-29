#ifndef MESHCHECKS_H
#define MESHCHECKS_H

#include <algorithm>
#include <glm/glm.hpp>
#include <map>
#include <utility>

#include "core/retopology.h"

/// \brief returns true if every edge joins two faces that run along it in opposite directions.
inline bool isClosed(const PolygonMesh& mesh)
{
   std::map<std::pair<uint32_t, uint32_t>, int> edges;
   for (const auto& face : mesh.faces)
   {
      for (size_t i = 0; i < 4; ++i)
      {
         ++edges[{face.corners[i], face.corners[(i + 1) % 4]}];
      }
   }
   return std::ranges::all_of(
      edges,
      [&](const auto& edge)
      {
         const auto other = edges.find({edge.first.second, edge.first.first});
         return (edge.second == 1) && (other != edges.end()) && (other->second == 1);
      }
   );
}

/// \brief returns true if a corner of the quad points inwards, so it would shade wrongly.
inline bool isFolded(const PolygonMesh& mesh, const PolygonFace& face)
{
   const auto corner = [&](size_t i) { return glm::dvec3(mesh.positions[face.corners[i % 4]]); };
   const auto normal = [&](size_t i) { return glm::cross(corner(i + 1) - corner(i), corner(i + 2) - corner(i + 1)); };
   return (glm::dot(normal(0), normal(1)) <= 0) || (glm::dot(normal(0), normal(2)) <= 0) || (glm::dot(normal(0), normal(3)) <= 0);
}

#endif  // MESHCHECKS_H
