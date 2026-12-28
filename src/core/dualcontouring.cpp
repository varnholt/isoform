#include "core/dualcontouring.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <numeric>
#include <unordered_map>

namespace dualcontouring
{
namespace
{
constexpr int cube_corners = 8;
constexpr int cube_edges = 12;
constexpr int face_corners = 4;
// A direction of the plane fit counts when its weight reaches this share of the strongest one. Below it, the
// normals in the cell barely differ (a smooth curve, not an edge), and following it would only move the vertex
// along the surface by noise.
constexpr float feature_share = 0.05f;
constexpr int jacobi_sweeps = 12;
// how far a vertex kept near its cell may reach past the cell's faces, as a share of the cell
constexpr float near_cell_margin = 0.5f;

glm::ivec3 axisStep(int axis)
{
   glm::ivec3 step(0);
   step[axis] = 1;
   return step;
}

/// cube corner c sits at (c & 1, (c >> 1) & 1, (c >> 2) & 1)
glm::ivec3 cornerOffset(int corner)
{
   return {corner & 1, (corner >> 1) & 1, (corner >> 2) & 1};
}

/// the 12 cube edges as axis * 4 + j, where j is the lower corner's position on the two other axes
int edgeIndex(int axis, int lower_corner)
{
   const int first = (axis == 0) ? 1 : 0;
   const int second = (axis == 2) ? 1 : 2;
   return axis * 4 + ((lower_corner >> first) & 1) + 2 * ((lower_corner >> second) & 1);
}

struct CubeEdge
{
   int axis = 0;
   int lower = 0;  //!< corner at the lower end
};

std::array<CubeEdge, cube_edges> cubeEdges()
{
   std::array<CubeEdge, cube_edges> edges{};
   for (int axis = 0; axis < 3; ++axis)
   {
      for (int corner = 0; corner < cube_corners; ++corner)
      {
         if (((corner >> axis) & 1) == 0)
         {
            edges[edgeIndex(axis, corner)] = {axis, corner};
         }
      }
   }
   return edges;
}

/// the 6 faces of a cube, each as its 4 corners in cyclic order and the edges between neighbouring ones
struct CubeFace
{
   std::array<int, face_corners> corners{};
   std::array<int, face_corners> edges{};  //!< edges[k] joins corners[k] and corners[k + 1]
};

std::array<CubeFace, 6> cubeFaces()
{
   std::array<CubeFace, 6> faces{};
   for (int axis = 0; axis < 3; ++axis)
   {
      const int u = (axis + 1) % 3;
      const int v = (axis + 2) % 3;
      for (int side = 0; side < 2; ++side)
      {
         auto& face = faces[axis * 2 + side];
         const std::array<glm::ivec2, face_corners> cycle{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
         for (int k = 0; k < face_corners; ++k)
         {
            face.corners[k] = (side << axis) | (cycle[k].x << u) | (cycle[k].y << v);
         }
         for (int k = 0; k < face_corners; ++k)
         {
            const int a = face.corners[k];
            const int b = face.corners[(k + 1) % face_corners];
            const int differing = a ^ b;
            const int edge_axis = (differing == 1) ? 0 : ((differing == 2) ? 1 : 2);
            face.edges[k] = edgeIndex(edge_axis, a & b);
         }
      }
   }
   return faces;
}

/// reads samples as if the grid had one more layer of outside samples all around, like polygonize() does
class PaddedGrid
{
public:
   explicit PaddedGrid(const DistanceGrid& grid) : _grid(grid)
   {
   }

   bool contains(const glm::ivec3& p) const
   {
      return (p.x >= 0) && (p.y >= 0) && (p.z >= 0) && (p.x < _grid.size.x) && (p.y < _grid.size.y) && (p.z < _grid.size.z);
   }

   float at(const glm::ivec3& p) const
   {
      return contains(p) ? _grid.at(p.x, p.y, p.z) : _grid.cell_size;
   }

   glm::vec3 position(const glm::ivec3& p) const
   {
      return _grid.origin + _grid.cell_size * glm::vec3(p);
   }

private:
   const DistanceGrid& _grid;
};

/// keys of lattice points from -1 to size inclusive, shifted so they are never negative
class LatticeKeys
{
public:
   explicit LatticeKeys(const DistanceGrid& grid) : _x(static_cast<uint64_t>(grid.size.x) + 2), _y(static_cast<uint64_t>(grid.size.y) + 2)
   {
   }

   uint64_t point(const glm::ivec3& p) const
   {
      return ((static_cast<uint64_t>(p.z + 1) * _y) + static_cast<uint64_t>(p.y + 1)) * _x + static_cast<uint64_t>(p.x + 1);
   }

   uint64_t edge(const glm::ivec3& p, int axis) const
   {
      return point(p) * 3 + static_cast<uint64_t>(axis);
   }

private:
   uint64_t _x;
   uint64_t _y;
};

/// eigenvalues and unit eigenvectors (columns) of a symmetric 3x3 matrix, by Jacobi rotations
void symmetricEigen(glm::mat3 a, glm::vec3& values, glm::mat3& vectors)
{
   vectors = glm::mat3(1.0f);
   for (int sweep = 0; sweep < jacobi_sweeps; ++sweep)
   {
      for (int p = 0; p < 2; ++p)
      {
         for (int q = p + 1; q < 3; ++q)
         {
            const float apq = a[q][p];
            if (std::abs(apq) < 1e-12f)
            {
               continue;
            }
            const float theta = (a[q][q] - a[p][p]) / (2.0f * apq);
            const float t = std::copysign(1.0f, theta) / (std::abs(theta) + std::sqrt(theta * theta + 1.0f));
            const float c = 1.0f / std::sqrt(t * t + 1.0f);
            const float s = t * c;
            glm::mat3 rotation(1.0f);
            rotation[p][p] = c;
            rotation[q][q] = c;
            rotation[q][p] = s;
            rotation[p][q] = -s;
            a = glm::transpose(rotation) * a * rotation;
            vectors = vectors * rotation;
         }
      }
   }
   values = {a[0][0], a[1][1], a[2][2]};
}

glm::vec3 massPoint(const std::vector<const Crossing*>& crossings)
{
   glm::vec3 centre(0.0f);
   for (const auto* crossing : crossings)
   {
      centre += crossing->position;
   }
   return centre / static_cast<float>(crossings.size());
}

/// the point closest to all planes through the crossings, measured from their centre, so directions the planes do
/// not pin down (along a flat face, along an edge line) keep the centre's position
glm::vec3 fitVertex(const std::vector<const Crossing*>& crossings, const glm::vec3& cell_min, const glm::vec3& cell_max, bool in_cell)
{
   const glm::vec3 centre = massPoint(crossings);

   glm::mat3 normal_matrix(0.0f);
   glm::vec3 pull(0.0f);
   for (const auto* crossing : crossings)
   {
      const auto& n = crossing->normal;
      normal_matrix += glm::outerProduct(n, n);
      pull += n * glm::dot(n, crossing->position - centre);
   }
   glm::vec3 weights;
   glm::mat3 directions;
   symmetricEigen(normal_matrix, weights, directions);
   const float strongest = glm::max(weights.x, glm::max(weights.y, weights.z));
   const auto solve = [&](const glm::mat3& matrix, const glm::vec3& right)
   {
      glm::vec3 values;
      glm::mat3 vectors;
      symmetricEigen(matrix, values, vectors);
      glm::vec3 result(0.0f);
      for (int i = 0; i < 3; ++i)
      {
         if (values[i] > feature_share * strongest)
         {
            result += vectors[i] * (glm::dot(vectors[i], right) / values[i]);
         }
      }
      return result;
   };
   glm::vec3 offset = solve(normal_matrix, pull);
   const glm::vec3 size = cell_max - cell_min;
   if (in_cell)
   {
      // The best point near the cell: an axis that goes too far is held at that limit, and the planes
      // place the vertex along the others again. A corner just past the cell then becomes a point on the edge line
      // where it meets that limit, still on the surface, instead of a point pushed off it.
      const glm::vec3 low = cell_min - near_cell_margin * size - centre;
      const glm::vec3 high = cell_max + near_cell_margin * size - centre;
      glm::bvec3 held(false);
      for (int round = 0; round < 3; ++round)
      {
         bool changed = false;
         glm::vec3 fixed(0.0f);
         for (int axis = 0; axis < 3; ++axis)
         {
            if (!held[axis] && ((offset[axis] < low[axis]) || (offset[axis] > high[axis])))
            {
               held[axis] = true;
               changed = true;
            }
            if (held[axis])
            {
               fixed[axis] = glm::clamp(offset[axis], low[axis], high[axis]);
            }
         }
         if (!changed)
         {
            break;
         }
         glm::mat3 free_matrix = normal_matrix;
         glm::vec3 right = pull - normal_matrix * fixed;
         for (int axis = 0; axis < 3; ++axis)
         {
            if (held[axis])
            {
               for (int k = 0; k < 3; ++k)
               {
                  free_matrix[axis][k] = 0.0f;
                  free_matrix[k][axis] = 0.0f;
               }
               right[axis] = 0.0f;
            }
         }
         offset = solve(free_matrix, right);
         for (int axis = 0; axis < 3; ++axis)
         {
            offset[axis] = held[axis] ? fixed[axis] : offset[axis];
         }
      }
      return centre + glm::clamp(offset, low, high);
   }
   // An edge or corner can lie just past the cell whose crossings point at it. Allowing the neighbouring cells keeps
   // it sharp; further out, nearly parallel planes would throw the vertex far off, so it stops at that margin.
   return glm::clamp(centre + offset, cell_min - size, cell_max + size);
}

/// the separate pieces of surface in one cell: crossed edges that the surface joins on the cube's faces. A face
/// crossed on all four edges always keeps its two inside corners apart, so both cells sharing it agree.
struct CellSurface
{
   std::array<int8_t, cube_edges> piece{};  //!< per edge: index of its piece, -1 when not crossed
   int piece_count = 0;
   uint32_t first_vertex = 0;
};

CellSurface cellSurface(const std::array<bool, cube_corners>& inside)
{
   static const auto edges = cubeEdges();
   static const auto faces = cubeFaces();
   std::array<int, cube_edges> parent{};
   std::iota(parent.begin(), parent.end(), 0);
   const auto root = [&](int e)
   {
      while (parent[e] != e)
      {
         e = parent[e] = parent[parent[e]];
      }
      return e;
   };
   const auto join = [&](int a, int b) { parent[root(a)] = root(b); };
   const auto crossed = [&](int e) { return inside[edges[e].lower] != inside[edges[e].lower | (1 << edges[e].axis)]; };

   for (const auto& face : faces)
   {
      std::array<int, face_corners> crossed_edges{};
      int count = 0;
      for (const int e : face.edges)
      {
         if (crossed(e))
         {
            crossed_edges[count++] = e;
         }
      }
      if (count == 2)
      {
         join(crossed_edges[0], crossed_edges[1]);
      }
      else if (count == face_corners)
      {
         // each inside corner gets its own arc between the two edges that meet there
         for (int k = 0; k < face_corners; ++k)
         {
            if (inside[face.corners[k]])
            {
               join(face.edges[(k + face_corners - 1) % face_corners], face.edges[k]);
            }
         }
      }
   }

   CellSurface surface;
   surface.piece.fill(-1);
   std::array<int8_t, cube_edges> piece_of_root{};
   piece_of_root.fill(-1);
   for (int e = 0; e < cube_edges; ++e)
   {
      if (!crossed(e))
      {
         continue;
      }
      auto& piece = piece_of_root[root(e)];
      if (piece < 0)
      {
         piece = static_cast<int8_t>(surface.piece_count++);
      }
      surface.piece[e] = piece;
   }
   return surface;
}
}  // namespace

std::vector<GridEdge> crossingEdges(const DistanceGrid& grid)
{
   std::vector<GridEdge> edges;
   if ((grid.size.x <= 0) || (grid.size.y <= 0) || (grid.size.z <= 0))
   {
      return edges;
   }
   const PaddedGrid samples(grid);
   for (int z = -1; z <= grid.size.z; ++z)
   {
      for (int y = -1; y <= grid.size.y; ++y)
      {
         for (int x = -1; x <= grid.size.x; ++x)
         {
            const glm::ivec3 point(x, y, z);
            const float value = samples.at(point);
            for (int axis = 0; axis < 3; ++axis)
            {
               const glm::ivec3 next = point + axisStep(axis);
               if (next[axis] > grid.size[axis])
               {
                  continue;
               }
               const float next_value = samples.at(next);
               if ((value < 0.0f) == (next_value < 0.0f))
               {
                  continue;
               }
               GridEdge edge;
               edge.point = point;
               edge.axis = axis;
               edge.from = samples.position(point);
               edge.to = samples.position(next);
               edge.from_value = value;
               edge.to_value = next_value;
               edge.on_border = !samples.contains(point) || !samples.contains(next);
               edges.push_back(edge);
            }
         }
      }
   }
   return edges;
}

Crossing estimate(const GridEdge& edge)
{
   Crossing crossing;
   const float t = edge.from_value / (edge.from_value - edge.to_value);
   crossing.position = edge.from + t * (edge.to - edge.from);
   crossing.normal = glm::vec3(axisStep(edge.axis)) * ((edge.from_value < 0.0f) ? 1.0f : -1.0f);
   return crossing;
}

Mesh contour(
   const DistanceGrid& grid,
   const std::vector<GridEdge>& edges,
   const std::vector<Crossing>& crossings,
   const Options& options,
   VertexCells* placement
)
{
   Mesh mesh;
   if (edges.empty() || (crossings.size() != edges.size()))
   {
      return mesh;
   }
   static const auto cube_edges_table = cubeEdges();
   const PaddedGrid samples(grid);
   const LatticeKeys keys(grid);

   // a measured normal that came out unusable (on an exact edge, in a degenerate field) falls back to the estimate
   std::vector<Crossing> checked(crossings);
   std::unordered_map<uint64_t, uint32_t> crossing_of_edge;
   crossing_of_edge.reserve(edges.size());
   for (std::size_t i = 0; i < edges.size(); ++i)
   {
      auto& normal = checked[i].normal;
      const float length = glm::length(normal);
      if (!std::isfinite(length) || (length <= 0.0f) || edges[i].on_border)
      {
         checked[i] = estimate(edges[i]);
      }
      else
      {
         normal /= length;
      }
      crossing_of_edge.emplace(keys.edge(edges[i].point, edges[i].axis), static_cast<uint32_t>(i));
   }

   std::unordered_map<uint64_t, CellSurface> cells;
   cells.reserve(edges.size());
   std::vector<const Crossing*> piece_crossings;
   const auto cellAt = [&](const glm::ivec3& origin) -> const CellSurface&
   {
      const auto [found, inserted] = cells.try_emplace(keys.point(origin));
      if (!inserted)
      {
         return found->second;
      }
      std::array<bool, cube_corners> inside{};
      for (int corner = 0; corner < cube_corners; ++corner)
      {
         inside[corner] = samples.at(origin + cornerOffset(corner)) < 0.0f;
      }
      auto& surface = found->second = cellSurface(inside);
      surface.first_vertex = static_cast<uint32_t>(mesh.positions.size());
      const glm::vec3 cell_min = samples.position(origin);
      const glm::vec3 cell_max = cell_min + glm::vec3(grid.cell_size);
      for (int piece = 0; piece < surface.piece_count; ++piece)
      {
         piece_crossings.clear();
         for (int e = 0; e < cube_edges; ++e)
         {
            if (surface.piece[e] == piece)
            {
               const auto& edge = cube_edges_table[e];
               const auto index = crossing_of_edge.find(keys.edge(origin + cornerOffset(edge.lower), edge.axis));
               if (index != crossing_of_edge.end())
               {
                  piece_crossings.push_back(&checked[index->second]);
               }
            }
         }
         const glm::vec3 middle = 0.5f * (cell_min + cell_max);
         mesh.positions.push_back(
            piece_crossings.empty() ? middle : fitVertex(piece_crossings, cell_min, cell_max, options.vertex_in_cell)
         );
         if (placement != nullptr)
         {
            placement->cells.push_back(origin);
            placement->mass_points.push_back(piece_crossings.empty() ? middle : massPoint(piece_crossings));
         }
      }
      return surface;
   };

   mesh.indices.reserve(edges.size() * 6);
   for (std::size_t i = 0; i < edges.size(); ++i)
   {
      const auto& edge = edges[i];
      const int u = (edge.axis + 1) % 3;
      const int v = (edge.axis + 2) % 3;
      // the four cells around the edge, counter-clockwise seen from the edge's upper end
      const std::array<glm::ivec2, face_corners> around{{{-1, -1}, {0, -1}, {0, 0}, {-1, 0}}};
      std::array<uint32_t, face_corners> quad{};
      for (int k = 0; k < face_corners; ++k)
      {
         glm::ivec3 origin = edge.point;
         origin[u] += around[k].x;
         origin[v] += around[k].y;
         const int corner = ((-around[k].x) << u) | ((-around[k].y) << v);
         const auto& cell = cellAt(origin);
         quad[k] = cell.first_vertex + static_cast<uint32_t>(cell.piece[edgeIndex(edge.axis, corner)]);
      }
      // counter-clockwise faces the upper end; the surface faces away from the inside end
      if (edge.from_value >= 0.0f)
      {
         std::swap(quad[1], quad[3]);
      }
      // split along the diagonal whose two triangles follow the surface normal best
      const auto& n = checked[i].normal;
      const auto agreement = [&](uint32_t a, uint32_t b, uint32_t c)
      {
         const glm::vec3 cross = glm::cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
         const float length = glm::length(cross);
         return (length > 0.0f) ? glm::dot(cross / length, n) : 0.0f;
      };
      const float first = glm::min(agreement(quad[0], quad[1], quad[2]), agreement(quad[0], quad[2], quad[3]));
      const float second = glm::min(agreement(quad[0], quad[1], quad[3]), agreement(quad[1], quad[2], quad[3]));
      if (first >= second)
      {
         mesh.indices.insert(mesh.indices.end(), {quad[0], quad[1], quad[2], quad[0], quad[2], quad[3]});
      }
      else
      {
         mesh.indices.insert(mesh.indices.end(), {quad[0], quad[1], quad[3], quad[1], quad[2], quad[3]});
      }
   }
   return mesh;
}
}  // namespace dualcontouring
