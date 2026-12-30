#include "core/seamproto.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <numbers>
#include <tuple>
#include <utility>

namespace seamproto
{
namespace
{
/// \brief collects the vertices and faces of a layout, welding vertices that share a position.
class Builder
{
public:
   explicit Builder(Layout& layout) : _layout(layout)
   {
   }

   uint32_t vertex(glm::vec3 p)
   {
      const auto key = std::make_tuple(std::llround(p.x * 1.0e4), std::llround(p.y * 1.0e4), std::llround(p.z * 1.0e4));
      const auto found = _index.find(key);
      if (found != _index.end())
      {
         return found->second;
      }
      const auto index = static_cast<uint32_t>(_layout.mesh.positions.size());
      _layout.mesh.positions.push_back(p);
      _index.emplace(key, index);
      return index;
   }

   void quad(int part, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
   {
      _layout.mesh.faces.push_back(PolygonFace{{a, b, c, d}});
      _layout.facePart.push_back(part);
   }

private:
   Layout& _layout;
   std::map<std::tuple<long long, long long, long long>, uint32_t> _index;
};

using Edge = std::pair<uint32_t, uint32_t>;

Edge undirected(uint32_t a, uint32_t b)
{
   return {std::min(a, b), std::max(a, b)};
}

void reverseFace(PolygonFace& face)
{
   // Quads only: keeps the diagonal between corners 0 and 2.
   std::swap(face.corners[1], face.corners[3]);
}

/// \brief turns every face the same way round, so that each edge is walked once in each direction, and makes the
/// surface point outward by its enclosed volume.
void orientConsistently(PolygonMesh& mesh)
{
   std::map<Edge, std::vector<std::size_t>> facesByEdge;
   for (std::size_t f = 0; f < mesh.faces.size(); ++f)
   {
      for (int i = 0; i < 4; ++i)
      {
         facesByEdge[undirected(mesh.faces[f].corners[i], mesh.faces[f].corners[(i + 1) % 4])].push_back(f);
      }
   }

   std::vector<bool> visited(mesh.faces.size(), false);
   for (std::size_t seed = 0; seed < mesh.faces.size(); ++seed)
   {
      if (visited[seed])
      {
         continue;
      }
      visited[seed] = true;
      std::deque<std::size_t> queue{seed};
      while (!queue.empty())
      {
         const auto f = queue.front();
         queue.pop_front();
         for (int i = 0; i < 4; ++i)
         {
            const auto from = mesh.faces[f].corners[i];
            const auto to = mesh.faces[f].corners[(i + 1) % 4];
            for (const auto g : facesByEdge[undirected(from, to)])
            {
               if (visited[g])
               {
                  continue;
               }
               visited[g] = true;
               // A neighbour that walks the shared edge the same way as f must be turned round.
               for (int j = 0; j < 4; ++j)
               {
                  if (mesh.faces[g].corners[j] == from && mesh.faces[g].corners[(j + 1) % 4] == to)
                  {
                     reverseFace(mesh.faces[g]);
                     break;
                  }
               }
               queue.push_back(g);
            }
         }
      }
   }

   double volume = 0.0;
   for (const auto& face : mesh.faces)
   {
      const auto& a = mesh.positions[face.corners[0]];
      for (int i = 1; i + 1 < 4; ++i)
      {
         const auto& b = mesh.positions[face.corners[i]];
         const auto& c = mesh.positions[face.corners[i + 1]];
         volume += glm::dot(a, glm::cross(b, c));
      }
   }
   if (volume < 0.0)
   {
      for (auto& face : mesh.faces)
      {
         reverseFace(face);
      }
   }
}

int segmentsFor(float length, float target)
{
   return std::max(1, static_cast<int>(std::lround(length / target)));
}
}  // namespace

Layout plateWithCylinder(float halfSide, float thickness, float radius, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // The one count shared by both circles: a multiple of four, so the square outline gets the same number of
   // points on each side.
   const int circleCount = std::max(4, static_cast<int>(std::lround(2.0 * std::numbers::pi * radius / targetEdge)));
   const int perSide = std::max(1, static_cast<int>(std::lround(circleCount / 4.0)));
   const int n = 4 * perSide;
   const int height = segmentsFor(thickness, targetEdge);
   const double averageRadialLength = 0.5 * (1.0 + std::numbers::sqrt2) * halfSide - radius;
   const int rings = std::max(1, static_cast<int>(std::lround(averageRadialLength / targetEdge)));
   const float halfThickness = 0.5f * thickness;

   std::vector<glm::vec3> circle(n);
   std::vector<glm::vec3> outline(n);  // the square outline, reached along the same ray as the circle point
   for (int j = 0; j < n; ++j)
   {
      const double angle = 2.0 * std::numbers::pi * j / n;
      const double dx = std::cos(angle);
      const double dy = std::sin(angle);
      const double reach = halfSide / std::max(std::abs(dx), std::abs(dy));
      circle[j] = {static_cast<float>(radius * dx), static_cast<float>(radius * dy), 0.0f};
      outline[j] = {static_cast<float>(reach * dx), static_cast<float>(reach * dy), 0.0f};
   }

   // The plate: a ring of quads from the hole to the outline, on the top and on the bottom, and the outline's wall.
   for (const float z : {halfThickness, -halfThickness})
   {
      auto ring = [&](int k, int j)
      {
         const float t = static_cast<float>(k) / static_cast<float>(rings);
         const glm::vec3 c = circle[j % n];
         const glm::vec3 o = outline[j % n];
         return build.vertex({(1.0f - t) * c.x + t * o.x, (1.0f - t) * c.y + t * o.y, z});
      };
      for (int k = 0; k < rings; ++k)
      {
         for (int j = 0; j < n; ++j)
         {
            build.quad(0, ring(k, j), ring(k, j + 1), ring(k + 1, j + 1), ring(k + 1, j));
         }
      }
   }

   auto wallVertex = [&](const std::vector<glm::vec3>& points, int j, int i)
   {
      const glm::vec3 p = points[j % n];
      return build.vertex({p.x, p.y, halfThickness - thickness * i / height});
   };
   for (int j = 0; j < n; ++j)
   {
      for (int i = 0; i < height; ++i)
      {
         build.quad(
            0, wallVertex(outline, j, i), wallVertex(outline, j + 1, i), wallVertex(outline, j + 1, i + 1), wallVertex(outline, j, i + 1)
         );
         build.quad(
            1, wallVertex(circle, j, i), wallVertex(circle, j + 1, i), wallVertex(circle, j + 1, i + 1), wallVertex(circle, j, i + 1)
         );
      }
   }

   orientConsistently(layout.mesh);
   layout.seamCounts = {n, n};
   return layout;
}

Layout unionOfBoxes(glm::vec3 minA, glm::vec3 maxA, glm::vec3 minB, glm::vec3 maxB, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // Per axis: the box edges cut the lattice; every interval between two cuts gets the same number of cells.
   std::array<std::vector<float>, 3> lattice;
   for (int axis = 0; axis < 3; ++axis)
   {
      std::vector<float> cuts{minA[axis], maxA[axis], minB[axis], maxB[axis]};
      std::sort(cuts.begin(), cuts.end());
      cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
      lattice[axis].push_back(cuts.front());
      for (std::size_t c = 0; c + 1 < cuts.size(); ++c)
      {
         const int cells = segmentsFor(cuts[c + 1] - cuts[c], targetEdge);
         for (int s = 1; s <= cells; ++s)
         {
            lattice[axis].push_back(cuts[c] + (cuts[c + 1] - cuts[c]) * s / cells);
         }
      }
   }

   const glm::ivec3 cells{
      static_cast<int>(lattice[0].size()) - 1, static_cast<int>(lattice[1].size()) - 1, static_cast<int>(lattice[2].size()) - 1
   };
   auto inside = [&](glm::vec3 p, glm::vec3 lo, glm::vec3 hi)
   { return p.x > lo.x && p.x < hi.x && p.y > lo.y && p.y < hi.y && p.z > lo.z && p.z < hi.z; };
   auto cellInside = [&](glm::ivec3 c, int& part)
   {
      const glm::vec3 centre{
         0.5f * (lattice[0][c.x] + lattice[0][c.x + 1]),
         0.5f * (lattice[1][c.y] + lattice[1][c.y + 1]),
         0.5f * (lattice[2][c.z] + lattice[2][c.z + 1])
      };
      const bool inA = inside(centre, minA, maxA);
      const bool inB = inside(centre, minB, maxB);
      part = (inB && !inA) ? 1 : 0;
      return inA || inB;
   };
   auto valid = [&](glm::ivec3 c) { return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < cells.x && c.y < cells.y && c.z < cells.z; };

   for (int x = 0; x < cells.x; ++x)
   {
      for (int y = 0; y < cells.y; ++y)
      {
         for (int z = 0; z < cells.z; ++z)
         {
            const glm::ivec3 c{x, y, z};
            int part = 0;
            if (!cellInside(c, part))
            {
               continue;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
               for (const int side : {-1, 1})
               {
                  glm::ivec3 next = c;
                  next[axis] += side;
                  int nextPart = 0;
                  if (valid(next) && cellInside(next, nextPart))
                  {
                     continue;
                  }
                  // The quad lies on the cell's face facing the outside, and it belongs to the cell's part.
                  const int plane = side > 0 ? c[axis] + 1 : c[axis];
                  const int b = (axis + 1) % 3;
                  const int d = (axis + 2) % 3;
                  auto corner = [&](int ib, int id)
                  {
                     glm::vec3 p{};
                     p[axis] = lattice[axis][plane];
                     p[b] = lattice[b][ib];
                     p[d] = lattice[d][id];
                     return build.vertex(p);
                  };
                  build.quad(part, corner(c[b], c[d]), corner(c[b] + 1, c[d]), corner(c[b] + 1, c[d] + 1), corner(c[b], c[d] + 1));
               }
            }
         }
      }
   }

   orientConsistently(layout.mesh);

   // The crease: edges that have a part-0 face on one side and a part-1 face on the other.
   std::map<Edge, std::vector<int>> partsByEdge;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      for (int i = 0; i < 4; ++i)
      {
         partsByEdge[undirected(layout.mesh.faces[f].corners[i], layout.mesh.faces[f].corners[(i + 1) % 4])].push_back(layout.facePart[f]);
      }
   }
   int crease = 0;
   for (const auto& [edge, parts] : partsByEdge)
   {
      if (parts.size() == 2 && parts[0] != parts[1])
      {
         ++crease;
      }
   }
   layout.seamCounts = {crease};
   return layout;
}
}  // namespace seamproto
