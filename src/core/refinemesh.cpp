#include "core/refinemesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <numeric>
#include <unordered_map>

namespace
{

uint64_t edgeKey(uint32_t a, uint32_t b)
{
   return (static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

/// \brief the edges of a mesh, numbered, and the rings they form: edges that must take the same number of splits.
class EdgeRings
{
public:
   explicit EdgeRings(const PolygonMesh& mesh)
   {
      for (const auto& face : mesh.faces)
      {
         const int n = face.cornerCount();
         std::array<size_t, 4> ids{};
         for (int k = 0; k < n; ++k)
         {
            ids[k] = edge(face.corners[k], face.corners[(k + 1) % n]);
         }
         if (n == 4)
         {
            join(ids[0], ids[2]);
            join(ids[1], ids[3]);
         }
         else
         {
            join(ids[0], ids[1]);
            join(ids[1], ids[2]);
         }
      }
   }

   size_t edge(uint32_t a, uint32_t b)
   {
      const auto [it, added] = _ids.try_emplace(edgeKey(a, b), _ends.size());
      if (added)
      {
         _ends.push_back({std::min(a, b), std::max(a, b)});
         _parent.push_back(_parent.size());
      }
      return it->second;
   }

   size_t ring(size_t edge_id)
   {
      while (_parent[edge_id] != edge_id)
      {
         _parent[edge_id] = _parent[_parent[edge_id]];
         edge_id = _parent[edge_id];
      }
      return edge_id;
   }

   size_t count() const
   {
      return _ends.size();
   }

   std::array<uint32_t, 2> ends(size_t edge_id) const
   {
      return _ends[edge_id];
   }

private:
   void join(size_t a, size_t b)
   {
      a = ring(a);
      b = ring(b);
      if (a != b)
      {
         _parent[std::max(a, b)] = std::min(a, b);
      }
   }

   std::unordered_map<uint64_t, size_t> _ids;
   std::vector<std::array<uint32_t, 2>> _ends;
   std::vector<size_t> _parent;
};

}  // namespace

PolygonMesh refineToEdgeLength(const PolygonMesh& mesh, float edge)
{
   if (!(edge > 0.f))
   {
      return mesh;
   }
   return refineEdges(
      mesh,
      [&](uint32_t a, uint32_t b)
      { return std::max(1, static_cast<int>(std::ceil(glm::distance(mesh.positions[a], mesh.positions[b]) / edge - 0.25f))); }
   );
}

PolygonMesh refineEdges(const PolygonMesh& mesh, const std::function<int(uint32_t, uint32_t)>& pieces)
{
   if (mesh.faces.empty())
   {
      return mesh;
   }
   EdgeRings rings(mesh);
   // splits per ring: the most any of its edges needs
   std::vector<int> splits(rings.count(), 1);
   for (size_t e = 0; e < rings.count(); ++e)
   {
      const auto [a, b] = rings.ends(e);
      const int needed = std::max(1, pieces(a, b));
      auto& most = splits[rings.ring(e)];
      most = std::max(most, needed);
   }
   PolygonMesh out;
   out.positions = mesh.positions;
   // the corners along each edge, from its lower corner id to its higher one, ends included
   std::vector<std::vector<uint32_t>> along(rings.count());
   for (size_t e = 0; e < rings.count(); ++e)
   {
      const auto [a, b] = rings.ends(e);
      const int n = splits[rings.ring(e)];
      auto& corners = along[e];
      corners.push_back(a);
      for (int i = 1; i < n; ++i)
      {
         corners.push_back(static_cast<uint32_t>(out.positions.size()));
         out.positions.push_back(glm::mix(mesh.positions[a], mesh.positions[b], static_cast<float>(i) / static_cast<float>(n)));
      }
      corners.push_back(b);
   }
   // the corners from `from` to `to` along their edge
   const auto side = [&](uint32_t from, uint32_t to)
   {
      auto corners = along[rings.edge(from, to)];
      if (corners.front() != from)
      {
         std::ranges::reverse(corners);
      }
      return corners;
   };
   const auto add = [&](glm::vec3 p)
   {
      out.positions.push_back(p);
      return static_cast<uint32_t>(out.positions.size() - 1);
   };
   for (const auto& face : mesh.faces)
   {
      const auto& c = face.corners;
      if (face.quad())
      {
         // sides: bottom c0->c1, right c1->c2, top c3->c2, left c0->c3
         const auto bottom = side(c[0], c[1]), right = side(c[1], c[2]), top = side(c[3], c[2]), left = side(c[0], c[3]);
         const int n = static_cast<int>(bottom.size()) - 1, m = static_cast<int>(left.size()) - 1;
         std::vector<std::vector<uint32_t>> grid(m + 1, std::vector<uint32_t>(n + 1));
         for (int j = 0; j <= m; ++j)
         {
            for (int i = 0; i <= n; ++i)
            {
               if (j == 0)
               {
                  grid[j][i] = bottom[i];
               }
               else if (j == m)
               {
                  grid[j][i] = top[i];
               }
               else if (i == 0)
               {
                  grid[j][i] = left[j];
               }
               else if (i == n)
               {
                  grid[j][i] = right[j];
               }
               else
               {
                  // Coons patch: blend of the two pairs of opposite sides, less the corners counted twice
                  const float u = static_cast<float>(i) / static_cast<float>(n), v = static_cast<float>(j) / static_cast<float>(m);
                  const auto& p = out.positions;
                  const glm::vec3 lofted_v = glm::mix(p[bottom[i]], p[top[i]], v), lofted_u = glm::mix(p[left[j]], p[right[j]], u);
                  const glm::vec3 bilinear = glm::mix(glm::mix(p[c[0]], p[c[1]], u), glm::mix(p[c[3]], p[c[2]], u), v);
                  grid[j][i] = add(lofted_v + lofted_u - bilinear);
               }
            }
         }
         for (int j = 0; j < m; ++j)
         {
            for (int i = 0; i < n; ++i)
            {
               out.faces.push_back({{grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]}});
            }
         }
         continue;
      }
      // a triangle: rows from side c0->c1 towards corner c2, every side split alike
      const auto base = side(c[0], c[1]), left = side(c[0], c[2]), right = side(c[1], c[2]);
      const int n = static_cast<int>(base.size()) - 1;
      std::vector<std::vector<uint32_t>> rows(n + 1);
      rows[0] = base;
      for (int j = 1; j <= n; ++j)
      {
         auto& row = rows[j];
         const int width = n - j;
         row.push_back(left[j]);
         for (int i = 1; i < width; ++i)
         {
            const float t = static_cast<float>(i) / static_cast<float>(width);
            row.push_back(add(glm::mix(out.positions[left[j]], out.positions[right[j]], t)));
         }
         if (width > 0)
         {
            row.push_back(right[j]);
         }
      }
      for (int j = 0; j < n; ++j)
      {
         const auto& low = rows[j];
         const auto& high = rows[j + 1];
         for (size_t i = 0; i + 1 < low.size(); ++i)
         {
            out.faces.push_back({{low[i], low[i + 1], high[i], high[i]}});
            if (i + 1 < high.size())
            {
               out.faces.push_back({{low[i + 1], high[i + 1], high[i], high[i]}});
            }
         }
      }
   }
   return out;
}
