#include "core/retopology.h"
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <map>
#include <set>

namespace
{
using Edge = std::pair<uint32_t, uint32_t>;
struct HalfEdge
{
   uint32_t from, to, opposite;
   size_t triangle;
   bool paired = false;
};
struct Candidate
{
   double cost;
   Edge diagonal;
   size_t first, second;
   PolygonFace face;
};

// Prefer right angles, similar edge lengths and a flat join. Reject reflex
// corners in the projection onto the average tangent plane.
double score(const Mesh& mesh, const PolygonFace& face, glm::dvec3 a, glm::dvec3 b)
{
   const double alignment = glm::dot(a, b);
   if (alignment < std::cos(glm::radians(25.0)))
   {
      return -1;
   }
   double shortest = 1e100, longest = 0, worst = 0;
   const auto& v = face.corners;
   for (int i = 0; i < 4; ++i)
   {
      const glm::dvec3 p = mesh.positions[v[i]];
      const auto next = glm::dvec3(mesh.positions[v[(i + 1) % 4]]) - p;
      const auto prev = glm::dvec3(mesh.positions[v[(i + 3) % 4]]) - p;
      if (glm::dot(glm::cross(next, prev), a + b) <= 0)
      {
         return -1;
      }
      const auto length = glm::length(next);
      shortest = std::min(shortest, length);
      longest = std::max(longest, length);
      worst = std::max(worst, std::abs(glm::dot(glm::normalize(next), glm::normalize(prev))));
   }
   if (longest > 3 * shortest || worst > std::cos(glm::radians(40.0)))
   {
      return -1;
   }
   return worst + (1 - shortest / longest) + 2 * (1 - alignment);
}
}  // namespace

std::expected<PolygonMesh, std::string> pairTriangles(const Mesh& mesh)
{
   if (mesh.indices.size() % 3)
   {
      return std::unexpected("Incomplete triangle");
   }
   std::map<Edge, HalfEdge> edges;
   std::set<std::array<uint32_t, 3>> seen;
   std::vector<glm::dvec3> normals;
   std::vector<Candidate> candidates;
   for (size_t t = 0; t < mesh.triangleCount(); ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      std::array<uint32_t, 3> key{v[0], v[1], v[2]};
      std::sort(key.begin(), key.end());
      if (key.back() >= mesh.positions.size())
      {
         return std::unexpected("Invalid vertex index");
      }
      if (!seen.insert(key).second)
      {
         return std::unexpected("Duplicate triangle");
      }
      const glm::dvec3 p = mesh.positions[v[0]];
      const auto n = glm::cross(glm::dvec3(mesh.positions[v[1]]) - p, glm::dvec3(mesh.positions[v[2]]) - p);
      const auto length = glm::length(n);
      if (!std::isfinite(length) || length == 0)
      {
         return std::unexpected("Invalid triangle area");
      }
      normals.push_back(n / length);
      for (int i = 0; i < 3; ++i)
      {
         const HalfEdge h{v[i], v[(i + 1) % 3], v[(i + 2) % 3], t};
         const Edge edge = std::minmax(h.from, h.to);
         auto [it, inserted] = edges.emplace(edge, h);
         if (inserted)
         {
            continue;
         }
         auto& old = it->second;
         if (old.paired)
         {
            return std::unexpected("Non-manifold edge");
         }
         if (old.from == h.from)
         {
            return std::unexpected("Inconsistent winding");
         }
         old.paired = true;
         PolygonFace face{{old.from, h.opposite, old.to, old.opposite}};
         const double cost = score(mesh, face, normals[old.triangle], normals[t]);
         if (cost >= 0)
         {
            candidates.push_back({cost, edge, old.triangle, t, face});
         }
      }
   }
   std::sort(
      candidates.begin(),
      candidates.end(),
      [](const Candidate& a, const Candidate& b) { return a.cost == b.cost ? a.diagonal < b.diagonal : a.cost < b.cost; }
   );
   PolygonMesh result{mesh.positions, {}};
   std::vector<bool> used(mesh.triangleCount());
   for (const auto& c : candidates)
   {
      if (used[c.first] || used[c.second])
      {
         continue;
      }
      used[c.first] = used[c.second] = true;
      result.faces.push_back(c.face);
   }
   for (size_t t = 0; t < used.size(); ++t)
   {
      if (used[t])
      {
         continue;
      }
      const auto* v = mesh.indices.data() + 3 * t;
      result.faces.push_back({{v[0], v[1], v[2], v[2]}});
   }
   return result;
}

Mesh PolygonMesh::triangulate() const
{
   Mesh result{positions, {}};
   for (const auto& face : faces)
   {
      const auto& v = face.corners;
      result.indices.insert(result.indices.end(), {v[0], v[1], v[2]});
      if (face.quad())
      {
         result.indices.insert(result.indices.end(), {v[0], v[2], v[3]});
      }
   }
   return result;
}
