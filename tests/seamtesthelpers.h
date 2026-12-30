#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "check.h"
#include "core/seamnetwork.h"
#include "core/seamproto.h"

/// \brief a laid-out case as plain triangles, the way a real model arrives.
inline seamproto::PartSurface trianglesOf(const seamproto::Layout& layout)
{
   seamproto::PartSurface surface;
   surface.positions = layout.mesh.positions;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& c = layout.mesh.faces[f].corners;
      surface.triangles.push_back({c[0], c[1], c[2]});
      surface.triangles.push_back({c[0], c[2], c[3]});
      surface.triangleParts.insert(surface.triangleParts.end(), 2, layout.facePart[f]);
   }
   return surface;
}

inline constexpr float testCreaseAngle = 0.7f;  //!< 40 degrees

inline constexpr auto degrees_per_radian = 180.0 / 3.14159265358979323846;

/// \brief what the owner asked to be measured, for one laid-out case.
struct Metrics
{
   int faces = 0;
   int quads = 0;
   int folded = 0;           //!< quads whose corners do not turn the same way as the face normal
   int openEdges = 0;        //!< edges used by one face only
   int badEdges = 0;         //!< edges used twice in the same direction, or by three faces or more
   double angleDevMean = 0;  //!< mean |corner angle - 90 degrees|
   double angleDevMax = 0;   //!< worst |corner angle - 90 degrees|
   double edgeRatio = 0;     //!< longest edge over shortest edge
};

inline Metrics measure(const seamproto::Layout& layout)
{
   Metrics m;
   const auto& mesh = layout.mesh;
   std::map<std::pair<uint32_t, uint32_t>, int> directed;
   std::map<std::pair<uint32_t, uint32_t>, int> undirected;
   double shortest = 1e30;
   double longest = 0.0;
   double angleSum = 0.0;
   int angleCount = 0;

   for (const auto& face : mesh.faces)
   {
      ++m.faces;
      const int n = face.cornerCount();
      if (n == 4)
      {
         ++m.quads;
      }

      for (int i = 0; i < n; ++i)
      {
         const uint32_t from = face.corners[i];
         const uint32_t to = face.corners[(i + 1) % n];
         ++directed[{from, to}];
         ++undirected[{std::min(from, to), std::max(from, to)}];
         const double len = glm::distance(mesh.positions[from], mesh.positions[to]);
         shortest = std::min(shortest, len);
         longest = std::max(longest, len);
      }

      if (n != 4)
      {
         continue;
      }

      const auto& p0 = mesh.positions[face.corners[0]];
      const auto& p1 = mesh.positions[face.corners[1]];
      const auto& p2 = mesh.positions[face.corners[2]];
      const auto& p3 = mesh.positions[face.corners[3]];
      const glm::vec3 normal = glm::cross(p2 - p0, p3 - p1);
      const glm::vec3 corners[4] = {p0, p1, p2, p3};
      bool folded = false;
      for (int i = 0; i < 4; ++i)
      {
         const glm::vec3 prev = corners[(i + 3) % 4] - corners[i];
         const glm::vec3 next = corners[(i + 1) % 4] - corners[i];
         if (glm::dot(glm::cross(next, prev), normal) <= 0.0f)
         {
            folded = true;
         }
         const double cosine = glm::dot(glm::normalize(prev), glm::normalize(next));
         const double angle = std::acos(std::clamp(cosine, -1.0, 1.0)) * degrees_per_radian;
         const double dev = std::abs(angle - 90.0);
         angleSum += dev;
         ++angleCount;
         m.angleDevMax = std::max(m.angleDevMax, dev);
      }
      if (folded)
      {
         ++m.folded;
      }
   }

   for (const auto& [edge, count] : undirected)
   {
      if (count == 1)
      {
         ++m.openEdges;
      }
      else if (count > 2)
      {
         ++m.badEdges;
      }
      else
      {
         const auto [a, b] = edge;
         if (directed[{a, b}] != 1 || directed[{b, a}] != 1)
         {
            ++m.badEdges;
         }
      }
   }

   m.angleDevMean = angleCount > 0 ? angleSum / angleCount : 0.0;
   m.edgeRatio = shortest > 0.0 ? longest / shortest : 0.0;
   return m;
}

inline void printMetrics(const char* name, const Metrics& m)
{
   std::printf(
      "  %s: faces %d, quads %d, folded %d, open edges %d, bad edges %d, angle dev mean %.1f max %.1f, edge ratio %.2f\n",
      name,
      m.faces,
      m.quads,
      m.folded,
      m.openEdges,
      m.badEdges,
      m.angleDevMean,
      m.angleDevMax,
      m.edgeRatio
   );
}

/// \brief parts that use each vertex: the seam vertices are those used by more than one part.
inline std::map<uint32_t, std::set<int>> partsByVertex(const seamproto::Layout& layout)
{
   std::map<uint32_t, std::set<int>> parts;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& face = layout.mesh.faces[f];
      for (int i = 0; i < face.cornerCount(); ++i)
      {
         parts[face.corners[i]].insert(layout.facePart[f]);
      }
   }
   return parts;
}

/// \brief the number of edges between each pair of parts, by their numbers in ascending order.
inline std::map<std::pair<int, int>, int> seamEdges(const seamproto::Layout& layout)
{
   std::map<std::pair<uint32_t, uint32_t>, std::set<int>> partsByEdge;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& face = layout.mesh.faces[f];
      for (int i = 0; i < face.cornerCount(); ++i)
      {
         const auto [from, to] = std::minmax(face.corners[i], face.corners[(i + 1) % face.cornerCount()]);
         partsByEdge[{from, to}].insert(layout.facePart[f]);
      }
   }
   std::map<std::pair<int, int>, int> counts;
   for (const auto& [edge, parts] : partsByEdge)
   {
      if (parts.size() == 2)
      {
         ++counts[{*parts.begin(), *parts.rbegin()}];
      }
   }
   return counts;
}

inline Metrics checkClosedAllQuads(const char* name, const seamproto::Layout& layout)
{
   const auto m = measure(layout);
   printMetrics(name, m);
   CHECK(m.faces > 0);
   CHECK(m.quads == m.faces);
   CHECK(m.folded == 0);
   CHECK(m.openEdges == 0);
   CHECK(m.badEdges == 0);
   return m;
}
