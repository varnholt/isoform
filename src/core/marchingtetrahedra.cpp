#include "core/marchingtetrahedra.h"

#include <array>
#include <glm/geometric.hpp>
#include <unordered_map>
#include <vector>

namespace
{
constexpr auto cube_corner_count = 8;
constexpr auto tetrahedron_count = 6;
constexpr auto tetrahedron_corner_count = 4;
constexpr auto sign_case_count = 16;
constexpr auto max_triangles_per_tetrahedron = 2;
constexpr auto edge_mask_count = 8;  // the 7 positive lattice steps an edge can take, plus an unused 0
constexpr auto midpoint = 0.5f;

/// cube corner c sits at (c & 1, (c >> 1) & 1, (c >> 2) & 1); corner 0 to corner 7 is the main diagonal
glm::vec3 cornerOffset(int corner)
{
   return glm::vec3(static_cast<float>(corner & 1), static_cast<float>((corner >> 1) & 1), static_cast<float>((corner >> 2) & 1));
}

/// an edge of a tetrahedron, as two cube corners; the first is always a subset of the second in bits
struct CornerEdge
{
   int lower = 0;
   int upper = 0;
};

struct TriangleEdges
{
   std::array<CornerEdge, 3> edges;
};

struct SignCase
{
   std::array<TriangleEdges, max_triangles_per_tetrahedron> triangles;
   int triangle_count = 0;
};

using TetrahedronCases = std::array<SignCase, sign_case_count>;

/// every tetrahedron of the split walks from corner 0 to corner 7 one axis at a time, so all its edges
/// point in positive lattice directions and neighbouring cubes split their shared faces the same way
std::array<std::array<int, tetrahedron_corner_count>, tetrahedron_count> tetrahedra()
{
   constexpr std::array<std::array<int, 3>, tetrahedron_count> axis_orders{{
      {0, 1, 2},
      {0, 2, 1},
      {1, 0, 2},
      {1, 2, 0},
      {2, 0, 1},
      {2, 1, 0},
   }};
   constexpr auto last_corner = cube_corner_count - 1;

   std::array<std::array<int, tetrahedron_corner_count>, tetrahedron_count> result{};
   for (auto t = 0; t < tetrahedron_count; ++t)
   {
      const auto first = 1 << axis_orders[t][0];
      const auto second = first | (1 << axis_orders[t][1]);
      result[t] = {0, first, second, last_corner};
   }
   return result;
}

CornerEdge makeEdge(int a, int b)
{
   return ((a & b) == a) ? CornerEdge{a, b} : CornerEdge{b, a};
}

/// winds a triangle so its normal points from the inside corners to the outside corners; decided once on
/// edge midpoints, where no triangle is degenerate, so the winding never depends on sampled values
TriangleEdges orient(TriangleEdges triangle, const glm::vec3& outward)
{
   const auto point = [](const CornerEdge& edge) { return midpoint * (cornerOffset(edge.lower) + cornerOffset(edge.upper)); };
   const auto a = point(triangle.edges[0]);
   const auto b = point(triangle.edges[1]);
   const auto c = point(triangle.edges[2]);
   if (glm::dot(glm::cross(b - a, c - a), outward) < 0.0f)
   {
      std::swap(triangle.edges[1], triangle.edges[2]);
   }
   return triangle;
}

/// for each tetrahedron and each pattern of inside corners (bit i set = corner i inside), the triangles
std::array<TetrahedronCases, tetrahedron_count> buildCaseTable()
{
   std::array<TetrahedronCases, tetrahedron_count> table{};
   const auto corners_of = tetrahedra();
   for (auto t = 0; t < tetrahedron_count; ++t)
   {
      const auto& corners = corners_of[t];
      for (auto mask = 1; mask < (sign_case_count - 1); ++mask)
      {
         std::vector<int> inside;
         std::vector<int> outside;
         glm::vec3 inside_centre{0.0f};
         glm::vec3 outside_centre{0.0f};
         for (auto i = 0; i < tetrahedron_corner_count; ++i)
         {
            if ((mask & (1 << i)) != 0)
            {
               inside.push_back(corners[i]);
               inside_centre += cornerOffset(corners[i]);
            }
            else
            {
               outside.push_back(corners[i]);
               outside_centre += cornerOffset(corners[i]);
            }
         }
         const auto outward = (outside_centre / static_cast<float>(outside.size())) - (inside_centre / static_cast<float>(inside.size()));

         auto& sign_case = table[t][mask];
         if ((inside.size() == 1) || (outside.size() == 1))
         {
            // one corner is cut off by a single triangle
            const auto& lone = (inside.size() == 1) ? inside : outside;
            const auto& others = (inside.size() == 1) ? outside : inside;
            sign_case.triangles[0] =
               orient({{makeEdge(lone[0], others[0]), makeEdge(lone[0], others[1]), makeEdge(lone[0], others[2])}}, outward);
            sign_case.triangle_count = 1;
         }
         else
         {
            // two against two: the cut is a quad running around the tetrahedron, split into two triangles
            const auto e0 = makeEdge(inside[0], outside[0]);
            const auto e1 = makeEdge(inside[0], outside[1]);
            const auto e2 = makeEdge(inside[1], outside[1]);
            const auto e3 = makeEdge(inside[1], outside[0]);
            sign_case.triangles[0] = orient({{e0, e1, e2}}, outward);
            sign_case.triangles[1] = orient({{e0, e2, e3}}, outward);
            sign_case.triangle_count = 2;
         }
      }
   }
   return table;
}

/// reads samples as if the grid had one more layer of outside samples all around, which closes shapes that
/// touch the border. Outside samples read one cell size, so the closing cap lands within one cell past the
/// last sample instead of collapsing onto it as thin slivers.
class PaddedGrid
{
public:
   explicit PaddedGrid(const DistanceGrid& grid) : _grid(grid), _outside_value(grid.cell_size)
   {
   }

   float at(int x, int y, int z) const
   {
      if ((x < 0) || (y < 0) || (z < 0) || (x >= _grid.size.x) || (y >= _grid.size.y) || (z >= _grid.size.z))
      {
         return _outside_value;
      }
      return _grid.at(x, y, z);
   }

private:
   const DistanceGrid& _grid;
   float _outside_value;
};
}  // namespace

float DistanceGrid::at(int x, int y, int z) const
{
   return values[(static_cast<std::size_t>(z) * size.y + y) * size.x + x];
}

Mesh polygonize(const DistanceGrid& grid)
{
   static const auto case_table = buildCaseTable();
   static const auto corners_of = tetrahedra();

   Mesh mesh;
   if ((grid.size.x <= 0) || (grid.size.y <= 0) || (grid.size.z <= 0))
   {
      return mesh;
   }

   const PaddedGrid samples(grid);

   // lattice points run from -1 to size inclusive; shifted by one so the keys are never negative
   const auto lattice_x = static_cast<uint64_t>(grid.size.x) + 2;
   const auto lattice_y = static_cast<uint64_t>(grid.size.y) + 2;
   const auto edgeKey = [&](const glm::ivec3& point, int mask)
   {
      const auto index = ((static_cast<uint64_t>(point.z + 1) * lattice_y) + static_cast<uint64_t>(point.y + 1)) * lattice_x +
                         static_cast<uint64_t>(point.x + 1);
      return (index * edge_mask_count) + static_cast<uint64_t>(mask);
   };

   std::unordered_map<uint64_t, uint32_t> vertex_of_edge;
   std::array<float, cube_corner_count> values{};
   std::array<glm::ivec3, cube_corner_count> points{};

   for (auto z = -1; z < grid.size.z; ++z)
   {
      for (auto y = -1; y < grid.size.y; ++y)
      {
         for (auto x = -1; x < grid.size.x; ++x)
         {
            auto inside_count = 0;
            for (auto corner = 0; corner < cube_corner_count; ++corner)
            {
               points[corner] = glm::ivec3(x + (corner & 1), y + ((corner >> 1) & 1), z + ((corner >> 2) & 1));
               values[corner] = samples.at(points[corner].x, points[corner].y, points[corner].z);
               inside_count += (values[corner] < 0.0f) ? 1 : 0;
            }
            if ((inside_count == 0) || (inside_count == cube_corner_count))
            {
               continue;
            }

            const auto vertexOn = [&](const CornerEdge& edge)
            {
               const auto key = edgeKey(points[edge.lower], edge.upper ^ edge.lower);
               const auto [found, inserted] = vertex_of_edge.try_emplace(key, static_cast<uint32_t>(mesh.positions.size()));
               if (inserted)
               {
                  const auto a = values[edge.lower];
                  const auto b = values[edge.upper];
                  const auto t = a / (a - b);
                  const auto from = glm::vec3(points[edge.lower]);
                  const auto to = glm::vec3(points[edge.upper]);
                  mesh.positions.push_back(grid.origin + grid.cell_size * (from + t * (to - from)));
               }
               return found->second;
            };

            for (auto t = 0; t < tetrahedron_count; ++t)
            {
               const auto& corners = corners_of[t];
               auto mask = 0;
               for (auto i = 0; i < tetrahedron_corner_count; ++i)
               {
                  mask |= (values[corners[i]] < 0.0f) ? (1 << i) : 0;
               }
               const auto& sign_case = case_table[t][mask];
               for (auto i = 0; i < sign_case.triangle_count; ++i)
               {
                  for (const auto& edge : sign_case.triangles[i].edges)
                  {
                     mesh.indices.push_back(vertexOn(edge));
                  }
               }
            }
         }
      }
   }
   return mesh;
}
