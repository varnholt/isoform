#include "core/printmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vector_relational.hpp>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace printmesh
{
namespace
{
constexpr uint32_t corners = 3;
// A shell whose volume per surface area is below this share of a cell is a loose bit: a crumb of detail finer than
// the grid, or a hairline gap inside the solid. A slab thinner than about one cell, or a ball under three cells
// across, is below what the grid can hold and only in the way of the slicer.
constexpr double loose_shell_thickness = 0.5;
// how far a split vertex moves towards the middle of its own faces, so the two copies never meet again
constexpr float split_step = 0.25f;
// share of the way a crossing vertex moves towards its smooth position per round
constexpr float relax_step = 0.5f;
// rounds that pull towards the average of the cell's crossings, before the vertex follows its neighbours instead
constexpr int mass_point_rounds = 3;
constexpr int max_relax_rounds = 60;
// same reach past the cell as the contouring allows
constexpr float near_cell_margin = 0.5f;
// two faces sharing an edge count as folded onto each other above this angle between their normals
constexpr double folded_cosine = -0.9999;
// value of a sample turned inside: just inside, so the surface passes close to it
constexpr float filled_value = -0.1f;
constexpr int key_bits = 21;
constexpr int key_offset = 2;

class Parents
{
public:
   explicit Parents(std::size_t count) : _parent(count)
   {
      std::iota(_parent.begin(), _parent.end(), 0u);
   }

   uint32_t root(uint32_t i)
   {
      while (_parent[i] != i)
      {
         i = _parent[i] = _parent[_parent[i]];
      }
      return i;
   }

   void join(uint32_t a, uint32_t b)
   {
      _parent[root(a)] = root(b);
   }

private:
   std::vector<uint32_t> _parent;
};

uint32_t vertexOf(const Mesh& mesh, uint32_t triangle, uint32_t corner)
{
   return mesh.indices[triangle * corners + (corner % corners)];
}

uint64_t cellKey(const glm::ivec3& c)
{
   const auto part = [](int v) { return static_cast<uint64_t>(v + key_offset) & ((uint64_t{1} << key_bits) - 1); };
   return (part(c.z) << (2 * key_bits)) | (part(c.y) << key_bits) | part(c.x);
}

// ---- thickening what is thinner than the grid ---------------------------------------------------------------------

/// sample access with a layer of outside samples all around, as the contouring reads the grid
class Samples
{
public:
   explicit Samples(DistanceGrid& grid) : _grid(grid)
   {
   }

   bool contains(const glm::ivec3& p) const
   {
      return (p.x >= 0) && (p.y >= 0) && (p.z >= 0) && (p.x < _grid.size.x) && (p.y < _grid.size.y) && (p.z < _grid.size.z);
   }

   std::size_t index(const glm::ivec3& p) const
   {
      return (static_cast<std::size_t>(p.z) * _grid.size.y + p.y) * _grid.size.x + p.x;
   }

   bool inside(const glm::ivec3& p) const
   {
      return contains(p) && (_grid.values[index(p)] < 0.0f);
   }

   float& value(const glm::ivec3& p)
   {
      return _grid.values[index(p)];
   }

private:
   DistanceGrid& _grid;
};

glm::ivec3 cornerOffset(int corner)
{
   return {corner & 1, (corner >> 1) & 1, (corner >> 2) & 1};
}

/// the cube's corner (0 to 7) to turn inside, or -1 when the cube is fine: a face whose inside samples touch only
/// across its diagonal, or a cube whose two inside (or two outside) samples touch only across its long diagonal.
/// Those are the cells where one surface piece would meet another at a single edge or point.
int cornerToFill(Samples& samples, const glm::ivec3& origin)
{
   std::array<bool, 8> inside{};
   int inside_count = 0;
   for (int c = 0; c < 8; ++c)
   {
      inside[c] = samples.inside(origin + cornerOffset(c));
      inside_count += inside[c] ? 1 : 0;
   }
   if ((inside_count == 0) || (inside_count == 8))
   {
      return -1;
   }
   uint8_t candidates = 0;
   for (int axis = 0; axis < 3; ++axis)
   {
      const int u = 1 << ((axis + 1) % 3);
      const int v = 1 << ((axis + 2) % 3);
      for (int side = 0; side < 2; ++side)
      {
         const int a = side << axis;
         if ((inside[a] == inside[a | u | v]) && (inside[a | u] == inside[a | v]) && (inside[a] != inside[a | u]))
         {
            candidates |= static_cast<uint8_t>(inside[a] ? ((1 << (a | u)) | (1 << (a | v))) : ((1 << a) | (1 << (a | u | v))));
         }
      }
   }
   if ((candidates == 0) && ((inside_count == 2) || (inside_count == 6)))
   {
      for (int c = 0; c < 4; ++c)
      {
         const bool odd = (inside_count == 2) ? (inside[c] && inside[7 - c]) : (!inside[c] && !inside[7 - c]);
         if (odd)
         {
            for (int k = 0; k < 8; ++k)
            {
               candidates |= static_cast<uint8_t>(inside[k] ? 0 : (1 << k));
            }
         }
      }
   }
   int best = -1;
   float best_value = 0.0f;
   for (int c = 0; c < 8; ++c)
   {
      const glm::ivec3 p = origin + cornerOffset(c);
      if (((candidates >> c) & 1) && samples.contains(p) && ((best < 0) || (samples.value(p) < best_value)))
      {
         best = c;
         best_value = samples.value(p);
      }
   }
   return best;
}

/// turns outside samples inside until no cell holds two pieces of surface; returns the samples turned
std::vector<glm::ivec3> fillThinParts(DistanceGrid& grid)
{
   Samples samples(grid);
   std::vector<glm::ivec3> filled;
   std::vector<glm::ivec3> work;
   const float value = filled_value * grid.cell_size;
   // only ever outside to inside, so it ends: every fill leaves fewer outside samples
   const auto settle = [&](const glm::ivec3& start)
   {
      work.push_back(start);
      while (!work.empty())
      {
         const glm::ivec3 origin = work.back();
         work.pop_back();
         const int corner = cornerToFill(samples, origin);
         if (corner < 0)
         {
            continue;
         }
         const glm::ivec3 p = origin + cornerOffset(corner);
         samples.value(p) = value;
         filled.push_back(p);
         // the eight cubes around the sample, this one included, may have changed
         for (int c = 0; c < 8; ++c)
         {
            work.push_back(p - cornerOffset(c));
         }
      }
   };
   for (int z = -1; z < grid.size.z; ++z)
   {
      for (int y = -1; y < grid.size.y; ++y)
      {
         for (int x = -1; x < grid.size.x; ++x)
         {
            settle({x, y, z});
         }
      }
   }
   return filled;
}

// ---- crossing test ------------------------------------------------------------------------------------------------

using Triangle = std::array<glm::dvec3, corners>;

double orient(const glm::dvec3& a, const glm::dvec3& b, const glm::dvec3& c, const glm::dvec3& d)
{
   return glm::dot(glm::cross(b - a, c - a), d - a);
}

/// true when the segment pq passes through triangle abc (touching its border counts); not for coplanar input
bool segmentCrossesTriangle(const glm::dvec3& p, const glm::dvec3& q, const Triangle& t)
{
   const double sp = orient(t[0], t[1], t[2], p);
   const double sq = orient(t[0], t[1], t[2], q);
   if (((sp > 0.0) && (sq > 0.0)) || ((sp < 0.0) && (sq < 0.0)) || ((sp == 0.0) && (sq == 0.0)))
   {
      return false;
   }
   const double e0 = orient(p, q, t[0], t[1]);
   const double e1 = orient(p, q, t[1], t[2]);
   const double e2 = orient(p, q, t[2], t[0]);
   return ((e0 >= 0.0) && (e1 >= 0.0) && (e2 >= 0.0)) || ((e0 <= 0.0) && (e1 <= 0.0) && (e2 <= 0.0));
}

glm::dvec2 project(const glm::dvec3& p, int drop)
{
   return (drop == 0) ? glm::dvec2(p.y, p.z) : ((drop == 1) ? glm::dvec2(p.z, p.x) : glm::dvec2(p.x, p.y));
}

double cross2(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c)
{
   return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool segmentsCross2(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c, const glm::dvec2& d)
{
   const double d1 = cross2(a, b, c);
   const double d2 = cross2(a, b, d);
   const double d3 = cross2(c, d, a);
   const double d4 = cross2(c, d, b);
   return (((d1 > 0.0) && (d2 < 0.0)) || ((d1 < 0.0) && (d2 > 0.0))) && (((d3 > 0.0) && (d4 < 0.0)) || ((d3 < 0.0) && (d4 > 0.0)));
}

bool strictlyInside2(const glm::dvec2& p, const std::array<glm::dvec2, corners>& t)
{
   const double a = cross2(t[0], t[1], p);
   const double b = cross2(t[1], t[2], p);
   const double c = cross2(t[2], t[0], p);
   return ((a > 0.0) && (b > 0.0) && (c > 0.0)) || ((a < 0.0) && (b < 0.0) && (c < 0.0));
}

/// two triangles in one plane overlap when their edges cross or one holds a vertex of the other
bool coplanarOverlap(const Triangle& a, const Triangle& b, const glm::dvec3& normal)
{
   const glm::dvec3 n = glm::abs(normal);
   const int drop = ((n.x >= n.y) && (n.x >= n.z)) ? 0 : ((n.y >= n.z) ? 1 : 2);
   std::array<glm::dvec2, corners> pa{};
   std::array<glm::dvec2, corners> pb{};
   for (uint32_t i = 0; i < corners; ++i)
   {
      pa[i] = project(a[i], drop);
      pb[i] = project(b[i], drop);
   }
   for (uint32_t i = 0; i < corners; ++i)
   {
      for (uint32_t j = 0; j < corners; ++j)
      {
         if (segmentsCross2(pa[i], pa[(i + 1) % corners], pb[j], pb[(j + 1) % corners]))
         {
            return true;
         }
      }
   }
   for (uint32_t i = 0; i < corners; ++i)
   {
      if (strictlyInside2(pa[i], pb) || strictlyInside2(pb[i], pa))
      {
         return true;
      }
   }
   return false;
}

/// two triangles in one plane that share corner a[sa] == b[sb] overlap when a far corner of one lies inside the
/// other, or their far edges cross
bool coplanarOverlapBeyondCorner(const Triangle& a, const Triangle& b, uint32_t sa, uint32_t sb)
{
   const glm::dvec3 n = glm::abs(glm::cross(a[1] - a[0], a[2] - a[0]));
   const int drop = ((n.x >= n.y) && (n.x >= n.z)) ? 0 : ((n.y >= n.z) ? 1 : 2);
   std::array<glm::dvec2, corners> pa{};
   std::array<glm::dvec2, corners> pb{};
   for (uint32_t i = 0; i < corners; ++i)
   {
      pa[i] = project(a[i], drop);
      pb[i] = project(b[i], drop);
   }
   for (uint32_t k = 1; k < corners; ++k)
   {
      if (strictlyInside2(pa[(sa + k) % corners], pb) || strictlyInside2(pb[(sb + k) % corners], pa))
      {
         return true;
      }
   }
   return segmentsCross2(pa[(sa + 1) % corners], pa[(sa + 2) % corners], pb[(sb + 1) % corners], pb[(sb + 2) % corners]);
}

bool coplanar(const Triangle& a, const Triangle& b)
{
   const glm::dvec3 normal = glm::cross(a[1] - a[0], a[2] - a[0]);
   const double length = glm::length(normal);
   const double scale = std::max({glm::length(a[1] - a[0]), glm::length(a[2] - a[0]), glm::length(b[1] - b[0])});
   if ((length <= 0.0) || (scale <= 0.0))
   {
      return false;
   }
   const double tolerance = 1e-9 * scale;
   for (const auto& p : b)
   {
      if (std::abs(glm::dot(normal / length, p - a[0])) > tolerance)
      {
         return false;
      }
   }
   return true;
}

/// whether triangles a and b of the mesh cross. Shared corners are compared by index, as a slicer sees the file.
bool trianglesCross(const Mesh& mesh, uint32_t ta, uint32_t tb)
{
   std::array<uint32_t, corners> ia{};
   std::array<uint32_t, corners> ib{};
   Triangle a{};
   Triangle b{};
   for (uint32_t i = 0; i < corners; ++i)
   {
      ia[i] = vertexOf(mesh, ta, i);
      ib[i] = vertexOf(mesh, tb, i);
      a[i] = glm::dvec3(mesh.positions[ia[i]]);
      b[i] = glm::dvec3(mesh.positions[ib[i]]);
   }
   std::array<int, corners> shared_in_b{-1, -1, -1};
   int shared = 0;
   for (uint32_t i = 0; i < corners; ++i)
   {
      for (uint32_t j = 0; j < corners; ++j)
      {
         if (ia[i] == ib[j])
         {
            shared_in_b[i] = static_cast<int>(j);
            ++shared;
         }
      }
   }
   if (shared == 3)
   {
      return true;
   }
   if (shared == 2)
   {
      // a shared edge: they cross only when folded flat onto each other
      const glm::dvec3 na = glm::cross(a[1] - a[0], a[2] - a[0]);
      const glm::dvec3 nb = glm::cross(b[1] - b[0], b[2] - b[0]);
      const double length = glm::length(na) * glm::length(nb);
      return (length > 0.0) && ((glm::dot(na, nb) / length) < folded_cosine);
   }
   if (shared == 1)
   {
      // the faces meet at one corner; beyond it, the edge facing that corner in one face crosses the other face
      const uint32_t sa =
         static_cast<uint32_t>(std::find_if(shared_in_b.begin(), shared_in_b.end(), [](int j) { return j >= 0; }) - shared_in_b.begin());
      const auto sb = static_cast<uint32_t>(shared_in_b[sa]);
      if (coplanar(a, b))
      {
         return coplanarOverlapBeyondCorner(a, b, sa, sb);
      }
      return segmentCrossesTriangle(a[(sa + 1) % corners], a[(sa + 2) % corners], b) ||
             segmentCrossesTriangle(b[(sb + 1) % corners], b[(sb + 2) % corners], a);
   }
   if (coplanar(a, b))
   {
      return coplanarOverlap(a, b, glm::cross(a[1] - a[0], a[2] - a[0]));
   }
   for (uint32_t i = 0; i < corners; ++i)
   {
      if (segmentCrossesTriangle(a[i], a[(i + 1) % corners], b) || segmentCrossesTriangle(b[i], b[(i + 1) % corners], a))
      {
         return true;
      }
   }
   return false;
}

// ---- triangles sorted into grid cells -----------------------------------------------------------------------------

/// every triangle listed under each cell its box touches; looked up by sorting instead of hashing, which keeps the
/// memory at one entry per cell and triangle
class TriangleCells
{
public:
   struct Box
   {
      glm::ivec3 low{0};
      glm::ivec3 high{0};
   };

   explicit TriangleCells(std::vector<Box> boxes) : _boxes(std::move(boxes))
   {
      for (uint32_t t = 0; t < _boxes.size(); ++t)
      {
         forEachCell(_boxes[t], [&](uint64_t key) { _entries.emplace_back(key, t); });
      }
      std::ranges::sort(_entries);
   }

   /// files triangle t under the cells of its new box as well; its old cells keep it, which only costs a test
   void update(uint32_t t, const Box& box)
   {
      _boxes[t] = box;
      forEachCell(box, [&](uint64_t key) { _moved[key].push_back(t); });
   }

   /// calls visit(other) once for every other triangle whose box shares a cell with triangle t's box
   template <typename Visit>
   void forEachNeighbour(uint32_t t, std::vector<uint32_t>& scratch, Visit visit) const
   {
      scratch.clear();
      forEachCell(
         _boxes[t],
         [&](uint64_t key)
         {
            auto it = std::ranges::lower_bound(_entries, std::pair<uint64_t, uint32_t>(key, 0u));
            for (; (it != _entries.end()) && (it->first == key); ++it)
            {
               if (it->second != t)
               {
                  scratch.push_back(it->second);
               }
               if (const auto moved = _moved.find(key); moved != _moved.end())
               {
                  for (const uint32_t other : moved->second)
                  {
                     if (other != t)
                     {
                        scratch.push_back(other);
                     }
                  }
               }
            }
         }
      );
      std::ranges::sort(scratch);
      const auto last = std::unique(scratch.begin(), scratch.end());
      for (auto it = scratch.begin(); it != last; ++it)
      {
         visit(*it);
      }
   }

private:
   template <typename Visit>
   static void forEachCell(const Box& box, Visit visit)
   {
      for (int z = box.low.z; z <= box.high.z; ++z)
      {
         for (int y = box.low.y; y <= box.high.y; ++y)
         {
            for (int x = box.low.x; x <= box.high.x; ++x)
            {
               visit(cellKey({x, y, z}));
            }
         }
      }
   }

   std::vector<Box> _boxes;
   std::vector<std::pair<uint64_t, uint32_t>> _entries;
   std::unordered_map<uint64_t, std::vector<uint32_t>> _moved;
};

/// true when the two triangles' bounding boxes do not touch, so they cannot cross
bool boxesApart(const Mesh& mesh, uint32_t a, uint32_t b)
{
   glm::vec3 low_a(mesh.positions[vertexOf(mesh, a, 0)]);
   glm::vec3 high_a(low_a);
   glm::vec3 low_b(mesh.positions[vertexOf(mesh, b, 0)]);
   glm::vec3 high_b(low_b);
   for (uint32_t i = 1; i < corners; ++i)
   {
      low_a = glm::min(low_a, mesh.positions[vertexOf(mesh, a, i)]);
      high_a = glm::max(high_a, mesh.positions[vertexOf(mesh, a, i)]);
      low_b = glm::min(low_b, mesh.positions[vertexOf(mesh, b, i)]);
      high_b = glm::max(high_b, mesh.positions[vertexOf(mesh, b, i)]);
   }
   return glm::any(glm::lessThan(high_a, low_b)) || glm::any(glm::lessThan(high_b, low_a));
}

/// marks every triangle that crosses another one; only pairs where at least one triangle is listed in `check`
std::size_t markCrossing(const Mesh& mesh, const TriangleCells& cells, const std::vector<uint32_t>& check, std::vector<uint8_t>& crossing)
{
   std::vector<uint32_t> scratch;
   std::size_t found = 0;
   for (const uint32_t t : check)
   {
      cells.forEachNeighbour(
         t,
         scratch,
         [&](uint32_t other)
         {
            if ((crossing[t] != 0) && (crossing[other] != 0))
            {
               return;
            }
            if (boxesApart(mesh, t, other))
            {
               return;
            }
            if (trianglesCross(mesh, t, other))
            {
               found += (crossing[t] == 0) ? 1 : 0;
               found += (crossing[other] == 0) ? 1 : 0;
               crossing[t] = 1;
               crossing[other] = 1;
            }
         }
      );
   }
   return found;
}

TriangleCells::Box boundingBox(const Mesh& mesh, uint32_t t, float cell, const glm::vec3& origin)
{
   glm::vec3 low(mesh.positions[vertexOf(mesh, t, 0)]);
   glm::vec3 high(low);
   for (uint32_t i = 1; i < corners; ++i)
   {
      low = glm::min(low, mesh.positions[vertexOf(mesh, t, i)]);
      high = glm::max(high, mesh.positions[vertexOf(mesh, t, i)]);
   }
   return {glm::ivec3(glm::floor((low - origin) / cell)), glm::ivec3(glm::floor((high - origin) / cell))};
}

std::vector<TriangleCells::Box> boundingBoxes(const Mesh& mesh, float cell, const glm::vec3& origin)
{
   std::vector<TriangleCells::Box> boxes(mesh.triangleCount());
   for (uint32_t t = 0; t < boxes.size(); ++t)
   {
      boxes[t] = boundingBox(mesh, t, cell, origin);
   }
   return boxes;
}

// ---- splitting where sheets meet ----------------------------------------------------------------------------------

/// for every corner (triangle * 3 + k), the corner of the neighbouring face across the edge that starts there
/// (k to k + 1). Where more than two faces share an edge, faces are paired around it so the pairs enclose the empty
/// wedges: the solid stays joined, and only the empty space is split.
std::vector<uint32_t> edgeNeighbours(const Mesh& mesh)
{
   const auto count = static_cast<uint32_t>(mesh.indices.size());
   std::vector<std::pair<uint64_t, uint32_t>> edges(count);
   for (uint32_t h = 0; h < count; ++h)
   {
      const uint32_t a = mesh.indices[h];
      const uint32_t b = mesh.indices[(h / corners) * corners + ((h + 1) % corners)];
      edges[h] = {(static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b), h};
   }
   std::ranges::sort(edges);
   std::vector<uint32_t> neighbour(count, UINT32_MAX);
   std::vector<std::pair<double, uint32_t>> around;
   for (std::size_t first = 0; first < edges.size();)
   {
      std::size_t last = first + 1;
      while ((last < edges.size()) && (edges[last].first == edges[first].first))
      {
         ++last;
      }
      if ((last - first) == 2)
      {
         neighbour[edges[first].second] = edges[first + 1].second;
         neighbour[edges[first + 1].second] = edges[first].second;
      }
      else if ((last - first) > 2)
      {
         const auto low = static_cast<uint32_t>(edges[first].first >> 32);
         const auto high = static_cast<uint32_t>(edges[first].first);
         const glm::dvec3 a(mesh.positions[low]);
         const glm::dvec3 axis = glm::normalize(glm::dvec3(mesh.positions[high]) - a);
         const glm::dvec3 helper = (std::abs(axis.x) < 0.9) ? glm::dvec3(1, 0, 0) : glm::dvec3(0, 1, 0);
         const glm::dvec3 e1 = glm::normalize(glm::cross(axis, helper));
         const glm::dvec3 e2 = glm::cross(axis, e1);
         around.clear();
         std::vector<bool> normal_turns_forward;
         for (std::size_t i = first; i < last; ++i)
         {
            const uint32_t h = edges[i].second;
            const uint32_t t = h / corners;
            const glm::dvec3 far(mesh.positions[vertexOf(mesh, t, (h % corners) + 2)]);
            const glm::dvec3 u = (far - a) - axis * glm::dot(far - a, axis);
            around.emplace_back(std::atan2(glm::dot(u, e2), glm::dot(u, e1)), h);
         }
         std::ranges::sort(around);
         // the face whose normal turns the same way as the sweep around the edge faces the empty wedge ahead of it
         std::size_t start = 0;
         for (std::size_t i = 0; i < around.size(); ++i)
         {
            const uint32_t t = around[i].second / corners;
            const glm::dvec3 p0(mesh.positions[vertexOf(mesh, t, 0)]);
            const glm::dvec3 normal =
               glm::cross(glm::dvec3(mesh.positions[vertexOf(mesh, t, 1)]) - p0, glm::dvec3(mesh.positions[vertexOf(mesh, t, 2)]) - p0);
            const glm::dvec3 far(mesh.positions[vertexOf(mesh, t, (around[i].second % corners) + 2)]);
            const glm::dvec3 u = (far - a) - axis * glm::dot(far - a, axis);
            if (glm::dot(normal, glm::cross(axis, u)) > 0.0)
            {
               start = i;
               break;
            }
         }
         for (std::size_t k = 0; (k + 1) < around.size(); k += 2)
         {
            const uint32_t h0 = around[(start + k) % around.size()].second;
            const uint32_t h1 = around[(start + k + 1) % around.size()].second;
            neighbour[h0] = h1;
            neighbour[h1] = h0;
         }
      }
      first = last;
   }
   return neighbour;
}

/// gives every fan of faces around a vertex its own copy of the vertex, so two sheets never share one. Returns the
/// copies made; placement grows with them.
std::size_t splitSharedVertices(Mesh& mesh, dualcontouring::VertexCells& placement, float cell_size, const glm::vec3& origin)
{
   const auto neighbour = edgeNeighbours(mesh);
   const auto count = static_cast<uint32_t>(mesh.indices.size());
   // corner h sits at the start of edge h; across edge h the neighbour's edge starts at the other end, so the
   // neighbour's corner at the same vertex is the one after it
   Parents fans(count);
   for (uint32_t h = 0; h < count; ++h)
   {
      const uint32_t other = neighbour[h];
      if (other == UINT32_MAX)
      {
         continue;
      }
      const uint32_t other_next = (other / corners) * corners + ((other + 1) % corners);
      fans.join(h, other_next);
   }
   std::vector<uint32_t> fan_vertex(count, UINT32_MAX);
   std::vector<uint32_t> first_fan(mesh.positions.size(), UINT32_MAX);
   std::vector<std::pair<uint32_t, uint32_t>> copies;  // (fan root, new vertex)
   for (uint32_t h = 0; h < count; ++h)
   {
      const uint32_t root = fans.root(h);
      if (fan_vertex[root] != UINT32_MAX)
      {
         continue;
      }
      const uint32_t vertex = mesh.indices[h];
      if (first_fan[vertex] == UINT32_MAX)
      {
         first_fan[vertex] = root;
         fan_vertex[root] = vertex;
      }
      else
      {
         fan_vertex[root] = static_cast<uint32_t>(mesh.positions.size());
         mesh.positions.push_back(mesh.positions[vertex]);
         placement.cells.push_back(placement.cells[vertex]);
         placement.mass_points.push_back(placement.mass_points[vertex]);
         copies.emplace_back(root, vertex);
      }
   }
   if (copies.empty())
   {
      return 0;
   }
   // every fan of a split vertex moves a little towards the middle of its own faces
   std::vector<glm::vec3> fan_middle(count, glm::vec3(0.0f));
   std::vector<uint32_t> fan_faces(count, 0);
   std::vector<bool> is_split(mesh.positions.size(), false);
   for (const auto& [root, original] : copies)
   {
      is_split[original] = true;
      is_split[fan_vertex[root]] = true;
   }
   for (uint32_t h = 0; h < count; ++h)
   {
      const uint32_t root = fans.root(h);
      mesh.indices[h] = fan_vertex[root];
      if (is_split[fan_vertex[root]])
      {
         const uint32_t t = h / corners;
         fan_middle[root] +=
            (mesh.positions[vertexOf(mesh, t, 0)] + mesh.positions[vertexOf(mesh, t, 1)] + mesh.positions[vertexOf(mesh, t, 2)]) / 3.0f;
         ++fan_faces[root];
      }
   }
   for (uint32_t h = 0; h < count; ++h)
   {
      const uint32_t root = fans.root(h);
      const uint32_t vertex = fan_vertex[root];
      if ((root != h) || !is_split[vertex] || (fan_faces[root] == 0))
      {
         continue;
      }
      const glm::vec3 target = fan_middle[root] / static_cast<float>(fan_faces[root]);
      const glm::vec3 low = origin + cell_size * glm::vec3(placement.cells[vertex]);
      const glm::vec3 margin(near_cell_margin * cell_size);
      auto& p = mesh.positions[vertex];
      p = glm::clamp(p + split_step * (target - p), low - margin, low + glm::vec3(cell_size) + margin);
      // the copies have their own smooth position now: pulling them back to the shared one would join them again
      placement.mass_points[vertex] = p;
   }
   return copies.size();
}

// ---- shells -------------------------------------------------------------------------------------------------------

std::vector<uint32_t> shellOfVertex(const Mesh& mesh, std::size_t& shell_count)
{
   Parents shells(mesh.positions.size());
   for (std::size_t i = 0; i < mesh.indices.size(); i += corners)
   {
      shells.join(mesh.indices[i], mesh.indices[i + 1]);
      shells.join(mesh.indices[i], mesh.indices[i + 2]);
   }
   std::vector<uint32_t> number(mesh.positions.size(), UINT32_MAX);
   std::vector<uint32_t> shell(mesh.positions.size(), UINT32_MAX);
   std::vector<bool> used(mesh.positions.size(), false);
   for (const uint32_t v : mesh.indices)
   {
      used[v] = true;
   }
   shell_count = 0;
   for (uint32_t v = 0; v < mesh.positions.size(); ++v)
   {
      if (!used[v])
      {
         continue;
      }
      auto& n = number[shells.root(v)];
      if (n == UINT32_MAX)
      {
         n = static_cast<uint32_t>(shell_count++);
      }
      shell[v] = n;
   }
   return shell;
}

/// drops shells that enclose less than a few cells, then the vertices no face uses
std::size_t removeLooseShells(Mesh& mesh, dualcontouring::VertexCells& placement, float cell_size)
{
   std::size_t shell_count = 0;
   const auto shell = shellOfVertex(mesh, shell_count);
   std::vector<double> volume(shell_count, 0.0);
   std::vector<double> area(shell_count, 0.0);
   for (std::size_t i = 0; i < mesh.indices.size(); i += corners)
   {
      const glm::dvec3 a(mesh.positions[mesh.indices[i]]);
      const glm::dvec3 b(mesh.positions[mesh.indices[i + 1]]);
      const glm::dvec3 c(mesh.positions[mesh.indices[i + 2]]);
      volume[shell[mesh.indices[i]]] += glm::dot(a, glm::cross(b, c)) / 6.0;
      area[shell[mesh.indices[i]]] += 0.5 * glm::length(glm::cross(b - a, c - a));
   }
   // the biggest solid always stays, however thin
   const auto biggest = static_cast<std::size_t>(std::ranges::max_element(volume) - volume.begin());
   std::size_t removed = 0;
   std::vector<bool> keep(shell_count, true);
   for (std::size_t s = 0; s < shell_count; ++s)
   {
      if ((s != biggest) && (std::abs(volume[s]) < loose_shell_thickness * cell_size * area[s]))
      {
         keep[s] = false;
         ++removed;
      }
   }
   if (removed == 0)
   {
      return 0;
   }
   std::vector<uint32_t> indices;
   indices.reserve(mesh.indices.size());
   for (std::size_t i = 0; i < mesh.indices.size(); i += corners)
   {
      if (keep[shell[mesh.indices[i]]])
      {
         indices.insert(
            indices.end(),
            mesh.indices.begin() + static_cast<std::ptrdiff_t>(i),
            mesh.indices.begin() + static_cast<std::ptrdiff_t>(i + corners)
         );
      }
   }
   std::vector<uint32_t> renumber(mesh.positions.size(), UINT32_MAX);
   Mesh compact;
   dualcontouring::VertexCells compact_placement;
   for (auto& v : indices)
   {
      if (renumber[v] == UINT32_MAX)
      {
         renumber[v] = static_cast<uint32_t>(compact.positions.size());
         compact.positions.push_back(mesh.positions[v]);
         compact_placement.cells.push_back(placement.cells[v]);
         compact_placement.mass_points.push_back(placement.mass_points[v]);
      }
      v = renumber[v];
   }
   compact.indices = std::move(indices);
   mesh = std::move(compact);
   placement = std::move(compact_placement);
   return removed;
}

// ---- pulling crossing faces apart ---------------------------------------------------------------------------------

/// moves the vertices of crossing faces towards a smooth position inside their cells until no face crosses another.
/// Returns the vertices moved; crossing_left gets the faces that still cross when the rounds run out.
std::size_t relaxCrossings(
   Mesh& mesh,
   const dualcontouring::VertexCells& placement,
   float cell_size,
   const glm::vec3& origin,
   std::size_t& crossing_left
)
{
   const std::size_t triangle_count = mesh.triangleCount();
   // triangles filed under the grid cells their boxes touch; a triangle that moves is filed again
   TriangleCells cells(boundingBoxes(mesh, cell_size, origin));

   std::vector<std::vector<uint32_t>> faces_of(mesh.positions.size());
   for (uint32_t t = 0; t < triangle_count; ++t)
   {
      for (uint32_t i = 0; i < corners; ++i)
      {
         faces_of[vertexOf(mesh, t, i)].push_back(t);
      }
   }

   std::vector<uint8_t> crossing(triangle_count, 0);
   std::vector<uint32_t> check(triangle_count);
   std::iota(check.begin(), check.end(), 0u);
   markCrossing(mesh, cells, check, crossing);

   std::vector<int> rounds_moved(mesh.positions.size(), 0);
   std::vector<uint8_t> marked(mesh.positions.size(), 0);
   std::vector<uint32_t> moving;
   std::size_t moved_total = 0;
   const glm::vec3 margin(near_cell_margin * cell_size);
   for (int round = 0; round < max_relax_rounds; ++round)
   {
      moving.clear();
      for (uint32_t t = 0; t < triangle_count; ++t)
      {
         if (crossing[t] == 0)
         {
            continue;
         }
         for (uint32_t i = 0; i < corners; ++i)
         {
            const uint32_t v = vertexOf(mesh, t, i);
            if (marked[v] == 0)
            {
               marked[v] = 1;
               moving.push_back(v);
            }
         }
      }
      if (moving.empty())
      {
         break;
      }
      // all targets first, from the positions before this round
      std::vector<glm::vec3> targets(moving.size());
      for (std::size_t k = 0; k < moving.size(); ++k)
      {
         const uint32_t v = moving[k];
         if (rounds_moved[v] < mass_point_rounds)
         {
            targets[k] = placement.mass_points[v];
            continue;
         }
         // the average of the neighbouring vertices: smooths a fold out where the crossings alone could not
         glm::vec3 sum(0.0f);
         int count = 0;
         for (const uint32_t t : faces_of[v])
         {
            for (uint32_t i = 0; i < corners; ++i)
            {
               const uint32_t other = vertexOf(mesh, t, i);
               if (other != v)
               {
                  sum += mesh.positions[other];
                  ++count;
               }
            }
         }
         targets[k] = (count > 0) ? sum / static_cast<float>(count) : mesh.positions[v];
      }
      for (std::size_t k = 0; k < moving.size(); ++k)
      {
         const uint32_t v = moving[k];
         marked[v] = 0;
         moved_total += (rounds_moved[v] == 0) ? 1 : 0;
         ++rounds_moved[v];
         const glm::vec3 low = origin + cell_size * glm::vec3(placement.cells[v]);
         auto& p = mesh.positions[v];
         p = glm::clamp(p + relax_step * (targets[k] - p), low - margin, low + glm::vec3(cell_size) + margin);
      }
      // test again every face around a moved vertex, against everything near it
      check.clear();
      for (const uint32_t v : moving)
      {
         for (const uint32_t t : faces_of[v])
         {
            if (crossing[t] != 2)
            {
               crossing[t] = 2;
               check.push_back(t);
            }
         }
      }
      for (const uint32_t t : check)
      {
         crossing[t] = 0;
         cells.update(t, boundingBox(mesh, t, cell_size, origin));
      }
      // a face that crossed one of the checked faces may be clear now too; recheck those neighbours as well
      std::vector<uint32_t> scratch;
      std::vector<uint32_t> also;
      for (const uint32_t t : check)
      {
         cells.forEachNeighbour(
            t,
            scratch,
            [&](uint32_t other)
            {
               if (crossing[other] == 1)
               {
                  crossing[other] = 0;
                  also.push_back(other);
               }
            }
         );
      }
      check.insert(check.end(), also.begin(), also.end());
      markCrossing(mesh, cells, check, crossing);
   }
   crossing_left = static_cast<std::size_t>(std::ranges::count_if(crossing, [](uint8_t c) { return c != 0; }));
   return moved_total;
}

std::size_t openEdges(const Mesh& mesh)
{
   const auto neighbour = edgeNeighbours(mesh);
   std::size_t open = 0;
   for (uint32_t h = 0; h < neighbour.size(); ++h)
   {
      const uint32_t other = neighbour[h];
      // the neighbour must run the other way along the edge
      if ((other == UINT32_MAX) || (mesh.indices[h] != mesh.indices[(other / corners) * corners + ((other + 1) % corners)]))
      {
         ++open;
      }
   }
   return open;
}
}  // namespace

std::vector<dualcontouring::GridEdge> crossingEdges(DistanceGrid& grid, Report* report)
{
   const auto filled = fillThinParts(grid);
   auto edges = dualcontouring::crossingEdges(grid);
   if (!filled.empty())
   {
      std::vector<uint64_t> keys;
      keys.reserve(filled.size());
      for (const auto& p : filled)
      {
         keys.push_back(cellKey(p));
      }
      std::ranges::sort(keys);
      for (auto& edge : edges)
      {
         glm::ivec3 upper = edge.point;
         upper[edge.axis] += 1;
         if (std::ranges::binary_search(keys, cellKey(edge.point)) || std::ranges::binary_search(keys, cellKey(upper)))
         {
            edge.on_border = true;
         }
      }
   }
   if (report != nullptr)
   {
      report->samples_filled = filled.size();
   }
   return edges;
}

Mesh contour(
   const DistanceGrid& grid,
   const std::vector<dualcontouring::GridEdge>& edges,
   const std::vector<dualcontouring::Crossing>& crossings,
   Report* report
)
{
   dualcontouring::Options options;
   options.vertex_in_cell = true;
   dualcontouring::VertexCells placement;
   Mesh mesh = dualcontouring::contour(grid, edges, crossings, options, &placement);
   Report result;
   result.samples_filled = (report != nullptr) ? report->samples_filled : 0;
   if (mesh.triangleCount() > 0)
   {
      result.vertices_split = splitSharedVertices(mesh, placement, grid.cell_size, grid.origin);
      result.loose_shells_removed = removeLooseShells(mesh, placement, grid.cell_size);
      result.vertices_moved = relaxCrossings(mesh, placement, grid.cell_size, grid.origin, result.crossing_triangles);
      result.open_edges = openEdges(mesh);
   }
   if (report != nullptr)
   {
      *report = result;
   }
   return mesh;
}

std::size_t countCrossingTriangles(const Mesh& mesh)
{
   if (mesh.triangleCount() == 0)
   {
      return 0;
   }
   // cells about the size of the longest edge keep the neighbour lists short
   float longest = 0.0f;
   for (uint32_t t = 0; t < mesh.triangleCount(); ++t)
   {
      for (uint32_t i = 0; i < corners; ++i)
      {
         longest = std::max(longest, glm::length(mesh.positions[vertexOf(mesh, t, i)] - mesh.positions[vertexOf(mesh, t, i + 1)]));
      }
   }
   if (longest <= 0.0f)
   {
      return 0;
   }
   glm::vec3 low = mesh.positions.front();
   for (const auto& p : mesh.positions)
   {
      low = glm::min(low, p);
   }
   const TriangleCells cells(boundingBoxes(mesh, longest, low));
   std::vector<uint8_t> crossing(mesh.triangleCount(), 0);
   std::vector<uint32_t> check(mesh.triangleCount());
   std::iota(check.begin(), check.end(), 0u);
   return markCrossing(mesh, cells, check, crossing);
}

std::size_t countShells(const Mesh& mesh)
{
   std::size_t count = 0;
   shellOfVertex(mesh, count);
   return count;
}

std::size_t countSolids(const Mesh& mesh)
{
   std::size_t count = 0;
   const auto shell = shellOfVertex(mesh, count);
   std::vector<double> volume(count, 0.0);
   for (std::size_t i = 0; i < mesh.indices.size(); i += corners)
   {
      const glm::dvec3 a(mesh.positions[mesh.indices[i]]);
      const glm::dvec3 b(mesh.positions[mesh.indices[i + 1]]);
      const glm::dvec3 c(mesh.positions[mesh.indices[i + 2]]);
      volume[shell[mesh.indices[i]]] += glm::dot(a, glm::cross(b, c));
   }
   return static_cast<std::size_t>(std::ranges::count_if(volume, [](double v) { return v > 0.0; }));
}
}  // namespace printmesh
