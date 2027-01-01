#include "core/thinparts.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
#include "core/parallelfor.h"
#include "core/plateremesh.h"

namespace
{
// A part that keeps its form keeps its area and its volume; a pinched one loses much of either.
constexpr double kept_area = 0.65;
constexpr double kept_volume = 0.5;
constexpr double swollen_volume = 1.5;  // a thin part whose corners stand off its surface gains volume instead
// A piece torn off a part counts as its remains when it is thinner than this share of a quad.
constexpr double remains_thickness = 0.5;
// A part that cannot be rebuilt well keeps its best mesh, unless that is thinner than this share of the part: a flat scrap.
constexpr double solid_thickness = 0.25;
// The mean thickness, in sample steps, from which the samples show a part's form. A plate thinner than one step falls
// between them in places and leaves loose strips.
constexpr double sampled_thickness = 0.5;
constexpr size_t smallest_mesh = 24;  // runtime triangles of a box with two quads per side

/// \brief the size of a closed surface.
struct Extent
{
   double area = 0;
   double volume = 0;  //!< negative for the wall of a hollow space

   /// \brief returns the mean thickness: exact for a wide plate, less for rounder forms (a third of a ball's diameter).
   double thickness() const
   {
      return (area > 0) ? 2 * std::abs(volume) / area : 0;
   }
};

Extent extentOf(const Mesh& mesh)
{
   Extent extent;
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const auto& a = mesh.positions[mesh.indices[t]];
      const auto across = glm::cross(mesh.positions[mesh.indices[t + 1]] - a, mesh.positions[mesh.indices[t + 2]] - a);
      extent.area += 0.5 * glm::length(across);
   }
   extent.volume = mesh.volume();
   return extent;
}

uint32_t rootOf(std::vector<uint32_t>& parent, uint32_t v)
{
   while (parent[v] != v)
   {
      parent[v] = parent[parent[v]];
      v = parent[v];
   }
   return v;
}

/// \brief splits a triangle mesh into its connected pieces, in the order of their first triangles.
std::vector<Mesh> connectedPieces(const Mesh& mesh)
{
   std::vector<uint32_t> parent(mesh.positions.size());
   std::iota(parent.begin(), parent.end(), 0u);
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      parent[rootOf(parent, mesh.indices[t + 1])] = rootOf(parent, mesh.indices[t]);
      parent[rootOf(parent, mesh.indices[t + 2])] = rootOf(parent, mesh.indices[t]);
   }
   constexpr uint32_t unset = std::numeric_limits<uint32_t>::max();
   std::vector<uint32_t> renumbered(mesh.positions.size(), unset);
   std::unordered_map<uint32_t, size_t> piece_of_root;
   std::vector<Mesh> pieces;
   for (const auto v : mesh.indices)
   {
      const auto [found, added] = piece_of_root.try_emplace(rootOf(parent, v), pieces.size());
      if (added)
      {
         pieces.emplace_back();
      }
      auto& piece = pieces[found->second];
      if (renumbered[v] == unset)
      {
         renumbered[v] = static_cast<uint32_t>(piece.positions.size());
         piece.positions.push_back(mesh.positions[v]);
      }
      piece.indices.push_back(renumbered[v]);
   }
   return pieces;
}

/// \brief splits a quad mesh into its connected pieces, in the order of their first faces.
std::vector<PolygonMesh> connectedPieces(const PolygonMesh& mesh)
{
   std::vector<uint32_t> parent(mesh.positions.size());
   std::iota(parent.begin(), parent.end(), 0u);
   for (const auto& face : mesh.faces)
   {
      for (int k = 1; k < face.cornerCount(); ++k)
      {
         parent[rootOf(parent, face.corners[k])] = rootOf(parent, face.corners[0]);
      }
   }
   std::unordered_map<uint32_t, size_t> piece_of_root;
   std::vector<PolygonMesh> pieces;
   for (const auto& face : mesh.faces)
   {
      const auto [found, added] = piece_of_root.try_emplace(rootOf(parent, face.corners[0]), pieces.size());
      if (added)
      {
         pieces.emplace_back().positions = mesh.positions;
      }
      pieces[found->second].faces.push_back(face);
   }
   for (auto& piece : pieces)
   {
      piece.removeUnusedCorners();
   }
   return pieces;
}

void append(PolygonMesh& mesh, const PolygonMesh& piece)
{
   const auto offset = static_cast<uint32_t>(mesh.positions.size());
   mesh.positions.insert(mesh.positions.end(), piece.positions.begin(), piece.positions.end());
   for (auto face : piece.faces)
   {
      for (auto& corner : face.corners)
      {
         corner += offset;
      }
      mesh.faces.push_back(face);
   }
}

/// \brief tells which part of the sampled surface lies nearest to a point.
class PartLocator
{
public:
   PartLocator(const std::vector<Mesh>& parts, float bucket_size) : _parts(parts), _bucket_size(bucket_size)
   {
      for (uint32_t part = 0; part < parts.size(); ++part)
      {
         for (uint32_t v = 0; v < parts[part].positions.size(); ++v)
         {
            _buckets[keyOf(bucketOf(parts[part].positions[v]))].emplace_back(part, v);
         }
      }
   }

   /// \brief returns the part most corners of the piece lie on, or nothing when none lies near any part.
   std::optional<size_t> partUnder(const PolygonMesh& piece) const
   {
      std::map<uint32_t, size_t> votes;
      for (const auto& p : piece.positions)
      {
         if (const auto part = nearest(p))
         {
            ++votes[*part];
         }
      }
      if (votes.empty())
      {
         return std::nullopt;
      }
      return std::ranges::max_element(votes, {}, [](const auto& vote) { return vote.second; })->first;
   }

private:
   glm::ivec3 bucketOf(glm::vec3 p) const
   {
      return glm::ivec3(glm::floor(p / _bucket_size));
   }

   static uint64_t keyOf(glm::ivec3 c)
   {
      constexpr uint64_t mask = (uint64_t{1} << 21) - 1;  // 21 bits per axis
      return ((static_cast<uint64_t>(c.x) & mask) << 42) | ((static_cast<uint64_t>(c.y) & mask) << 21) |
             (static_cast<uint64_t>(c.z) & mask);
   }

   std::optional<uint32_t> nearest(glm::vec3 p) const
   {
      const auto centre = bucketOf(p);
      std::optional<uint32_t> best;
      float closest = std::numeric_limits<float>::max();
      for (int dz = -1; dz <= 1; ++dz)
      {
         for (int dy = -1; dy <= 1; ++dy)
         {
            for (int dx = -1; dx <= 1; ++dx)
            {
               const auto found = _buckets.find(keyOf(centre + glm::ivec3(dx, dy, dz)));
               if (found == _buckets.end())
               {
                  continue;
               }
               for (const auto& [part, v] : found->second)
               {
                  const auto way = _parts[part].positions[v] - p;
                  if (const float distance = glm::dot(way, way); distance < closest)
                  {
                     closest = distance;
                     best = part;
                  }
               }
            }
         }
      }
      return best;
   }

   const std::vector<Mesh>& _parts;
   float _bucket_size;
   std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, uint32_t>>> _buckets;  //!< part and vertex
};

/// \brief one separate part of the sampled surface and the pieces of the quad mesh that lie on it.
struct Part
{
   Mesh surface;
   Extent extent;
   std::vector<PolygonMesh> pieces;
   std::optional<DistanceGrid> own_grid;  //!< set for a part cut out of another one: the samples of it alone
};

size_t trianglesOf(const std::vector<PolygonMesh>& pieces)
{
   return std::accumulate(pieces.begin(), pieces.end(), size_t{0}, [](size_t sum, const auto& p) { return sum + p.runtimeTriangles(); });
}

/// \brief removes the pieces that are remains of something thin torn off the part: all but the largest that are much
/// thinner than a quad. Returns the ones that went.
std::vector<PolygonMesh> removeRemains(std::vector<PolygonMesh>& pieces, double quad)
{
   if (pieces.size() < 2)
   {
      return {};
   }
   std::vector<Extent> extents;
   for (const auto& piece : pieces)
   {
      extents.push_back(extentOf(piece.triangulate()));
   }
   const auto largest = std::ranges::max_element(extents, {}, &Extent::area) - extents.begin();
   std::vector<PolygonMesh> kept, removed;
   for (size_t i = 0; i < pieces.size(); ++i)
   {
      if ((static_cast<std::ptrdiff_t>(i) == largest) || (extents[i].thickness() >= remains_thickness * quad))
      {
         kept.push_back(std::move(pieces[i]));
      }
      else
      {
         removed.push_back(std::move(pieces[i]));
      }
   }
   pieces = std::move(kept);
   return removed;
}

Extent extentOf(const std::vector<PolygonMesh>& pieces)
{
   Extent all;
   for (const auto& piece : pieces)
   {
      const auto extent = extentOf(piece.triangulate());
      all.area += extent.area;
      all.volume += extent.volume;
   }
   return all;
}

/// \brief rates how well the pieces together keep the form of the part: 1 or more when they keep enough of its area and
/// volume, 0 when nothing solid is left of it.
double formKept(const Extent& part, const std::vector<PolygonMesh>& pieces)
{
   const auto all = extentOf(pieces);
   const double area = all.area / part.area, volume = all.volume / part.volume;
   return (volume > 0) ? std::min({area / kept_area, volume / kept_volume, swollen_volume / volume}) : 0;
}

/// \brief returns true when the pieces are flat scraps, or nothing, where the part is solid.
bool isFlattened(const Extent& part, const std::vector<PolygonMesh>& pieces)
{
   const auto all = extentOf(pieces);
   return (all.volume / part.volume <= 0) || (all.thickness() < solid_thickness * part.thickness());
}

bool keepsForm(const Extent& part, const std::vector<PolygonMesh>& pieces)
{
   return formKept(part, pieces) >= 1;
}

/// \brief returns the piece of the grid around one part, with the inside of every other part turned outside.
DistanceGrid gridAroundPart(const DistanceGrid& grid, const Mesh& part)
{
   constexpr int margin = 3;  // cells
   glm::vec3 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
   for (const auto& p : part.positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   const auto first = glm::max(glm::ivec3(glm::floor((low - grid.origin) / grid.cell_size)) - margin, glm::ivec3(0));
   const auto last = glm::min(glm::ivec3(glm::ceil((high - grid.origin) / grid.cell_size)) + margin, grid.size - 1);
   DistanceGrid own;
   own.cell_size = grid.cell_size;
   own.size = last - first + 1;
   own.origin = grid.origin + glm::vec3(first) * grid.cell_size;
   own.values.reserve(static_cast<size_t>(own.size.x) * own.size.y * own.size.z);
   for (int z = first.z; z <= last.z; ++z)
   {
      for (int y = first.y; y <= last.y; ++y)
      {
         for (int x = first.x; x <= last.x; ++x)
         {
            own.values.push_back(grid.at(x, y, z));
         }
      }
   }
   const auto indexOf = [&](glm::ivec3 c) { return (static_cast<size_t>(c.z) * own.size.y + c.y) * own.size.x + c.x; };
   const auto isInGrid = [&](glm::ivec3 c)
   { return glm::all(glm::greaterThanEqual(c, glm::ivec3(0))) && glm::all(glm::lessThan(c, own.size)); };
   // The part's inside is every inside sample that can be reached from the cells its surface runs through.
   std::vector<bool> inside(own.values.size(), false);
   std::vector<glm::ivec3> open;
   const auto visit = [&](glm::ivec3 c)
   {
      if (isInGrid(c) && (own.values[indexOf(c)] < 0) && !inside[indexOf(c)])
      {
         inside[indexOf(c)] = true;
         open.push_back(c);
      }
   };
   for (const auto& p : part.positions)
   {
      const glm::ivec3 cell(glm::floor((p - own.origin) / own.cell_size));
      for (int corner = 0; corner < 8; ++corner)
      {
         visit(cell + glm::ivec3(corner & 1, (corner >> 1) & 1, corner >> 2));
      }
   }
   while (!open.empty())
   {
      const auto c = open.back();
      open.pop_back();
      for (int axis = 0; axis < 3; ++axis)
      {
         glm::ivec3 step(0);
         step[axis] = 1;
         visit(c + step);
         visit(c - step);
      }
   }
   for (size_t i = 0; i < own.values.size(); ++i)
   {
      if (!inside[i])
      {
         own.values[i] = std::abs(own.values[i]);
      }
   }
   return own;
}

float distanceToTriangle(glm::vec3 p, glm::vec3 a, glm::vec3 b, glm::vec3 c)
{
   const auto toSegment = [&](glm::vec3 from, glm::vec3 to)
   {
      const auto along = to - from;
      const float length = glm::dot(along, along);
      const float t = (length > 0) ? glm::clamp(glm::dot(p - from, along) / length, 0.f, 1.f) : 0.f;
      return glm::distance(p, from + t * along);
   };
   const auto normal = glm::cross(b - a, c - a);
   const bool above = (glm::dot(glm::cross(b - a, normal), p - a) <= 0) && (glm::dot(glm::cross(c - b, normal), p - b) <= 0) &&
                      (glm::dot(glm::cross(a - c, normal), p - c) <= 0);
   if (const float area = glm::length(normal); above && (area > 0))
   {
      return std::abs(glm::dot(normal, p - a)) / area;
   }
   return std::min({toSegment(a, b), toSegment(b, c), toSegment(c, a)});
}

/// \brief returns for every grid sample whether it lies inside the closed mesh, by the crossings along its column.
std::vector<bool> samplesInside(const DistanceGrid& grid, const Mesh& mesh)
{
   std::vector<std::vector<float>> columns(static_cast<size_t>(grid.size.x) * grid.size.y);
   // columns run a little beside the samples, so they do not pass exactly through corners and edges
   const glm::vec2 offset = glm::vec2(grid.origin) + grid.cell_size * glm::vec2(1.37e-3f, 2.11e-3f);
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const auto a = mesh.positions[mesh.indices[t]], b = mesh.positions[mesh.indices[t + 1]], c = mesh.positions[mesh.indices[t + 2]];
      const auto cross = [](glm::vec2 u, glm::vec2 v) { return u.x * v.y - u.y * v.x; };
      const float area = cross(glm::vec2(b - a), glm::vec2(c - a));
      if (area == 0)
      {
         continue;
      }
      const auto low = (glm::vec2(glm::min(a, glm::min(b, c))) - offset) / grid.cell_size;
      const auto high = (glm::vec2(glm::max(a, glm::max(b, c))) - offset) / grid.cell_size;
      for (int y = std::max(0, static_cast<int>(std::ceil(low.y))); y <= std::min(grid.size.y - 1, static_cast<int>(std::floor(high.y)));
           ++y)
      {
         for (int x = std::max(0, static_cast<int>(std::ceil(low.x))); x <= std::min(grid.size.x - 1, static_cast<int>(std::floor(high.x)));
              ++x)
         {
            const auto q = offset + grid.cell_size * glm::vec2(x, y);
            const float u = cross(glm::vec2(b) - q, glm::vec2(c) - q) / area;
            const float v = cross(glm::vec2(c) - q, glm::vec2(a) - q) / area;
            const float w = 1 - u - v;
            if ((u >= 0) && (v >= 0) && (w >= 0))
            {
               columns[static_cast<size_t>(y) * grid.size.x + x].push_back(u * a.z + v * b.z + w * c.z);
            }
         }
      }
   }
   std::vector<bool> inside(grid.values.size(), false);
   for (size_t column = 0; column < columns.size(); ++column)
   {
      auto& heights = columns[column];
      std::ranges::sort(heights);
      size_t below = 0;
      for (int z = 0; (z < grid.size.z) && !heights.empty(); ++z)
      {
         while ((below < heights.size()) && (heights[below] < grid.origin.z + static_cast<float>(z) * grid.cell_size))
         {
            ++below;
         }
         inside[static_cast<size_t>(z) * columns.size() + column] = (below % 2) == 1;
      }
   }
   return inside;
}

/// \brief measures distances to a triangle mesh up to a limit.
class NearbyTriangles
{
public:
   NearbyTriangles(const Mesh& mesh, float limit) : _mesh(mesh), _limit(limit)
   {
      for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
      {
         const auto [a, b, c] = cornersOf(t);
         const auto low = blockOf(glm::min(a, glm::min(b, c)) - limit), high = blockOf(glm::max(a, glm::max(b, c)) + limit);
         for (int z = low.z; z <= high.z; ++z)
         {
            for (int y = low.y; y <= high.y; ++y)
            {
               for (int x = low.x; x <= high.x; ++x)
               {
                  _blocks[{x, y, z}].push_back(t);
               }
            }
         }
      }
   }

   /// \brief returns the distance from the point to the mesh, or the limit when it is farther away.
   float distance(glm::vec3 p) const
   {
      float closest = _limit;
      const auto block = blockOf(p);
      if (const auto found = _blocks.find({block.x, block.y, block.z}); found != _blocks.end())
      {
         for (const auto t : found->second)
         {
            const auto [a, b, c] = cornersOf(t);
            closest = std::min(closest, distanceToTriangle(p, a, b, c));
         }
      }
      return closest;
   }

private:
   std::array<glm::vec3, 3> cornersOf(size_t t) const
   {
      return {_mesh.positions[_mesh.indices[t]], _mesh.positions[_mesh.indices[t + 1]], _mesh.positions[_mesh.indices[t + 2]]};
   }

   glm::ivec3 blockOf(glm::vec3 p) const
   {
      return glm::ivec3(glm::floor(p / _limit));
   }

   const Mesh& _mesh;
   float _limit;
   std::map<std::array<int, 3>, std::vector<size_t>> _blocks;  //!< the first index of each triangle within the limit
};

/// \brief returns how far each inside sample stands out of the closed mesh, at most `limit`: negative when the mesh covers
/// it, 0 for outside samples.
std::vector<float> heightsAbove(const DistanceGrid& grid, const Mesh& mesh, float limit)
{
   const auto covered = samplesInside(grid, mesh);
   const NearbyTriangles triangles(mesh, limit);
   std::vector<float> heights(grid.values.size(), 0.f);
   size_t i = 0;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x, ++i)
         {
            if (grid.values[i] < 0)
            {
               const float distance = triangles.distance(grid.origin + grid.cell_size * glm::vec3(x, y, z));
               heights[i] = covered[i] ? -distance : distance;
            }
         }
      }
   }
   return heights;
}

/// \brief finds the forms that `remains` were torn off (a wing on its struts): the sampled solid around the remains
/// where it stands out of the part's quads by more than `reach`. Each becomes a part of its own that ends just inside
/// the quads it stood on.
std::vector<Part> tornForms(const DistanceGrid& grid, const Part& part, const std::vector<PolygonMesh>& remains, float reach)
{
   PolygonMesh kept;
   for (const auto& piece : part.pieces)
   {
      append(kept, piece);
   }
   auto own = gridAroundPart(grid, part.surface);
   const auto height = heightsAbove(own, kept.triangulate(), reach);
   const glm::ivec3 size = own.size;
   const auto indexOf = [&](glm::ivec3 c) { return (static_cast<size_t>(c.z) * size.y + c.y) * size.x + c.x; };
   std::vector<bool> lost(own.values.size(), false);
   std::vector<glm::ivec3> open;
   // Start at the remains and spread through everything that stands out as far.
   const auto spread = [&](glm::ivec3 c, const auto& reaches)
   {
      if (glm::any(glm::lessThan(c, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(c, size)))
      {
         return;
      }
      if (const auto i = indexOf(c); (own.values[i] < 0) && !lost[i] && reaches(height[i]))
      {
         lost[i] = true;
         open.push_back(c);
      }
   };
   const auto forNeighbours = [](glm::ivec3 c, const auto& visit)
   {
      for (int axis = 0; axis < 3; ++axis)
      {
         glm::ivec3 step(0);
         step[axis] = 1;
         visit(c + step);
         visit(c - step);
      }
   };
   const auto standsOut = [&](float h) { return h >= reach; };
   for (const auto& piece : remains)
   {
      for (const auto& p : piece.positions)
      {
         const glm::ivec3 cell(glm::floor((p - own.origin) / own.cell_size));
         for (int corner = 0; corner < 8; ++corner)
         {
            spread(cell + glm::ivec3(corner & 1, (corner >> 1) & 1, corner >> 2), standsOut);
         }
      }
   }
   for (size_t next = 0; next < open.size(); ++next)
   {
      const auto c = open[next];  // a copy: `open` grows
      forNeighbours(c, [&](glm::ivec3 n) { spread(n, standsOut); });
   }
   // Follow each form down to the quads it stood on and one or two cells into them, never sideways along them.
   for (size_t next = 0; next < open.size(); ++next)
   {
      const auto c = open[next];
      const float below = height[indexOf(c)] - own.cell_size / 2;
      forNeighbours(c, [&](glm::ivec3 n) { spread(n, [&](float h) { return (h < below) && (h > -2 * own.cell_size); }); });
   }
   for (size_t i = 0; i < own.values.size(); ++i)
   {
      if (!lost[i])
      {
         own.values[i] = std::abs(own.values[i]);
      }
   }
   std::vector<Part> forms;
   for (auto& surface : connectedPieces(polygonize(own)))
   {
      const auto extent = extentOf(surface);
      if (extent.volume > 0)
      {
         auto alone = gridAroundPart(own, surface);
         forms.push_back({std::move(surface), extent, {}, std::move(alone)});
      }
   }
   return forms;
}

/// \brief returns the grid with only every so many samples kept, as few as still show a form `thickness` thick. The
/// quads of a small part need no more, and remeshing takes as long as there are samples.
DistanceGrid thinnedOut(const DistanceGrid& grid, double thickness)
{
   constexpr double cells_across = 3;
   const int stride = std::max(1, static_cast<int>(thickness / (cells_across * grid.cell_size)));
   if (stride == 1)
   {
      return grid;
   }
   DistanceGrid coarse;
   coarse.cell_size = grid.cell_size * static_cast<float>(stride);
   coarse.size = (grid.size - 1) / stride + 2;  // one more than fits: the last samples repeat the border, which is outside
   coarse.origin = grid.origin;
   coarse.values.reserve(static_cast<size_t>(coarse.size.x) * coarse.size.y * coarse.size.z);
   for (int z = 0; z < coarse.size.z; ++z)
   {
      for (int y = 0; y < coarse.size.y; ++y)
      {
         for (int x = 0; x < coarse.size.x; ++x)
         {
            const auto from = glm::min(glm::ivec3(x, y, z) * stride, grid.size - 1);
            coarse.values.push_back(grid.at(from.x, from.y, from.z));
         }
      }
   }
   return coarse;
}

/// \brief remeshes one part on its own, from quads of size `quad` to smaller ones until it keeps its form in one piece:
/// a plate as a plate, other forms with quads that suit their thickness. When that takes more than `ceiling` runtime
/// triangles, returns the attempt that kept the form best. Whether a mesh closes at one size can hang on rounding, so when
/// none did, a few sizes below the ceiling are tried before giving the part up; nothing when those do not close either.
std::vector<PolygonMesh>
remeshAlone(const Part& part, const DistanceGrid& grid, const QuadRemeshSettings& settings, double quad, size_t ceiling, StopToken stop)
{
   constexpr double finer = 0.8, plate_quads = 1.5;
   constexpr int attempts = 12;
   const auto fine = part.own_grid ? *part.own_grid : gridAroundPart(grid, part.surface);
   const double plate = plateThickness(part.surface, fine);
   const auto own = thinnedOut(fine, part.extent.thickness());
   const auto surface = (own.cell_size > fine.cell_size) ? polygonize(own) : part.surface;
   // the part's mesh in one piece, or nothing when it does not close, falls apart or takes too many triangles
   const auto meshWith = [&](size_t budget, double size) -> std::vector<PolygonMesh>
   {
      auto sized = settings;
      sized.budget = budget;
      const bool as_plate = (plate > 0) && (size > plate_quads * plate);
      const auto mesh = as_plate ? plateRemesh(own, plate, size, sized, stop) : quadRemesh(surface, own, sized, stop);
      if (!mesh || (mesh->runtimeTriangles() > ceiling))
      {
         return {};
      }
      auto pieces = connectedPieces(*mesh);
      return ((pieces.size() == 1) && (formKept(part.extent, pieces) > 0)) ? std::move(pieces) : std::vector<PolygonMesh>{};
   };
   std::vector<PolygonMesh> best;
   double best_form = 0;
   const auto quadFor = [&](size_t budget) { return std::sqrt(2 * part.extent.area / static_cast<double>(std::max<size_t>(budget, 1))); };
   size_t last = 0;
   for (int attempt = 0; (attempt < attempts) && (best_form < 1) && (last < ceiling) && !stop.stopRequested(); ++attempt, quad *= finer)
   {
      auto budget = std::max(smallest_mesh, static_cast<size_t>(2 * part.extent.area / (quad * quad)));
      if (budget > ceiling)
      {
         // as fine as the ceiling allows, unless that is what was tried last
         budget = ceiling;
         quad = quadFor(ceiling);
      }
      if ((budget == last) || (budget < smallest_mesh))
      {
         continue;
      }
      last = budget;
      auto pieces = meshWith(budget, quad);
      if (const double form = pieces.empty() ? 0 : formKept(part.extent, pieces); form > best_form)
      {
         best = std::move(pieces);
         best_form = form;
      }
   }
   if (!best.empty())
   {
      return best;
   }
   // Mostly none of these closes either, so they are tried at the same time; the finest that closes counts.
   constexpr std::array shares{0.9, 0.8, 0.7, 0.6};
   std::array<std::vector<PolygonMesh>, shares.size()> coarser;
   parallelFor(
      shares.size(),
      [&](size_t i)
      {
         const auto budget = static_cast<size_t>(shares[i] * static_cast<double>(ceiling));
         if ((budget >= smallest_mesh) && !stop.stopRequested())
         {
            coarser[i] = meshWith(budget, quadFor(budget));
         }
      }
   );
   const auto closed = std::ranges::find_if(coarser, [](const auto& pieces) { return !pieces.empty(); });
   return (closed != coarser.end()) ? std::move(*closed) : std::vector<PolygonMesh>{};
}

/// \brief meshes of the next few parts, made at the same time with the ceilings they are expected to get.
class RemeshedAhead
{
public:
   /// \brief returns true when the part's mesh is there and was made with this ceiling.
   bool has(size_t part, size_t ceiling) const
   {
      return (part >= _first) && (part - _first < _ceilings.size()) && (_ceilings[part - _first] == ceiling);
   }

   /// \brief returns how many parts to remesh next: one after a part that could be rebuilt, as it changes what the next
   /// ones get, and more the longer no part could.
   size_t nextCount() const
   {
      const size_t cores = std::max(1u, std::thread::hardware_concurrency());
      return std::min(_failed_in_a_row + 1, cores);
   }

   /// \brief notes whether the last part could be rebuilt.
   void note(bool rebuilt)
   {
      _failed_in_a_row = rebuilt ? 0 : _failed_in_a_row + 1;
   }

   /// \brief remeshes one part per ceiling, from `first` on, with remeshPart(part, ceiling).
   template <typename RemeshPart>
   void remesh(size_t first, std::vector<size_t> ceilings, const RemeshPart& remeshPart)
   {
      _first = first;
      _ceilings = std::move(ceilings);
      _meshes.assign(_ceilings.size(), {});
      parallelFor(_ceilings.size(), [&](size_t i) { _meshes[i] = remeshPart(_first + i, _ceilings[i]); });
   }

   /// \brief hands over the part's mesh, as separate pieces.
   std::vector<PolygonMesh> take(size_t part)
   {
      return std::move(_meshes[part - _first]);
   }

private:
   size_t _first = 0;
   size_t _failed_in_a_row = 0;
   std::vector<size_t> _ceilings;
   std::vector<std::vector<PolygonMesh>> _meshes;
};
}  // namespace

bool keepsForm(const Mesh& surface, const PolygonMesh& mesh)
{
   return keepsForm(extentOf(surface), std::vector{mesh});
}

MendedQuads mendThinParts(
   const Mesh& source,
   const DistanceGrid& grid,
   PolygonMesh quads,
   const QuadRemeshSettings& settings,
   size_t ceiling,
   StopToken stop,
   BelowSampleStep below_step
)
{
   auto pieces = connectedPieces(quads);
   auto surfaces = connectedPieces(source);
   if ((pieces.size() == 1) && (surfaces.size() == 1) && keepsForm(extentOf(source), pieces))
   {
      return {std::move(quads)};
   }
   const double quad =
      std::sqrt(2 * extentOf(quads.triangulate()).area / static_cast<double>(std::max<size_t>(quads.runtimeTriangles(), 1)));
   constexpr float buckets_across = 2;  // sample cells: a corner lies on the surface, next to several of its vertices
   std::vector<Part> parts;
   size_t strays = 0;  // pieces near no part of the surface
   {
      const PartLocator locator(surfaces, buckets_across * grid.cell_size);
      std::vector<std::vector<PolygonMesh>> on_part(surfaces.size() + 1);  // the last: near none, no part's surface
      for (auto& piece : pieces)
      {
         on_part[locator.partUnder(piece).value_or(surfaces.size())].push_back(std::move(piece));
      }
      strays = on_part.back().size();
      parts.resize(surfaces.size());
      for (size_t i = 0; i < surfaces.size(); ++i)
      {
         parts[i].pieces = std::move(on_part[i]);
      }
   }
   for (size_t i = 0; i < parts.size(); ++i)
   {
      parts[i].extent = extentOf(surfaces[i]);
      parts[i].surface = std::move(surfaces[i]);
   }

   MendedQuads result;
   result.removed = strays;
   size_t used = 0;
   std::vector<Part*> collapsed;
   Part* largest = &*std::ranges::max_element(parts, {}, [](const Part& part) { return part.extent.area; });
   std::vector<Part> torn_off;
   for (auto& part : parts)
   {
      const auto removed = removeRemains(part.pieces, quad);
      result.removed += removed.size();
      // A part thinner than a quad is remeshed whole when it is damaged; from a thicker one only thin forms are lost.
      const bool is_thin = part.extent.thickness() < quad;
      if (!removed.empty() && (part.extent.volume > 0) && !is_thin)
      {
         constexpr double reach = 0.25;       // quads stray from a curved surface by less than this share of their size
         constexpr double smallest_form = 2;  // quads' areas; smaller bits do not show at this quad size
         auto forms = tornForms(grid, part, removed, static_cast<float>(std::max<double>(reach * quad, 2 * grid.cell_size)));
         std::erase_if(forms, [&](const Part& form) { return form.extent.area < smallest_form * quad * quad; });
         std::ranges::move(forms, std::back_inserter(torn_off));
      }
      // Specks the sampling left (smaller than one quad) and the walls of hollow spaces are not worth quads of their own.
      const bool is_solid = part.extent.volume > 0;
      if ((!is_solid || (&part != largest)) && (part.extent.area < quad * quad))
      {
         result.removed += part.pieces.size();
         part.pieces.clear();
      }
      else if (is_solid && !keepsForm(part.extent, part.pieces))
      {
         if ((below_step == BelowSampleStep::LeaveOut) && (part.extent.thickness() < sampled_thickness * grid.cell_size))
         {
            result.lost = true;
            result.removed += part.pieces.size();
            part.pieces.clear();
            continue;
         }
         if (is_thin)
         {
            collapsed.push_back(&part);
            continue;
         }
         result.lost = true;
      }
      used += trianglesOf(part.pieces);
   }
   for (auto& form : torn_off)
   {
      collapsed.push_back(&form);
   }
   if (collapsed.empty() && (result.removed == 0))
   {
      result.mesh = std::move(quads);
      return result;
   }
   // Small parts first: they need the least. When an intact large part has used up the budget, the collapsed ones may
   // still take a share of it, and the large part is made again from what they leave.
   constexpr size_t shared_part = 4;  // the collapsed parts may take one in so many of the triangles
   const bool can_shrink = !std::ranges::contains(collapsed, largest);
   const size_t spare = ceiling - std::min(ceiling, used);
   size_t allowance = can_shrink ? std::max(spare, ceiling / shared_part) : spare;
   std::ranges::sort(collapsed, {}, [](const Part* part) { return part->extent.area; });
   // Each may take its share of the allowance and what the ones before it left. Shares grow with the size across, not
   // the area: a small part needs more quads for its area to keep its form.
   const auto weightOf = [](const Part& part) { return std::sqrt(part.extent.area); };
   double weights = 0;
   for (const auto* part : collapsed)
   {
      weights += weightOf(*part);
   }
   const auto ceilingFor = [&](const Part& part, size_t left, double weights_left)
   {
      const auto share = static_cast<size_t>(static_cast<double>(left) * weightOf(part) / weights_left);
      return std::min(std::max(share, smallest_mesh), left);
   };
   // What a part may take depends on what the parts before it took. Of a surface that fell into many shards hardly any
   // can be rebuilt, so after one that could not, the next few are remeshed at the same time as if none of them could.
   // A mesh made with another ceiling than the part gets in its turn is made again, so the result is the same as one
   // after another.
   RemeshedAhead ahead;
   for (size_t next = 0; next < collapsed.size(); ++next)
   {
      auto* part = collapsed[next];
      const size_t part_ceiling = ceilingFor(*part, allowance, weights);
      if (!ahead.has(next, part_ceiling))
      {
         std::vector<size_t> ceilings;
         size_t left = allowance;
         double weights_left = weights;
         for (size_t i = next; (i < collapsed.size()) && (ceilings.size() < ahead.nextCount()); ++i)
         {
            ceilings.push_back(ceilingFor(*collapsed[i], left, weights_left));
            weights_left -= weightOf(*collapsed[i]);
            left -= std::min(left, isFlattened(collapsed[i]->extent, collapsed[i]->pieces) ? 0 : trianglesOf(collapsed[i]->pieces));
         }
         ahead.remesh(
            next, std::move(ceilings), [&](size_t i, size_t most) { return remeshAlone(*collapsed[i], grid, settings, quad, most, stop); }
         );
      }
      auto alone = ahead.take(next);
      weights -= weightOf(*part);
      const double form = formKept(part->extent, alone);
      const bool rebuilt = !isFlattened(part->extent, alone) && (form > formKept(part->extent, part->pieces));
      ahead.note(rebuilt);
      if (rebuilt)
      {
         part->pieces = std::move(alone);
         ++result.rebuilt;
      }
      else if (isFlattened(part->extent, part->pieces))
      {
         part->pieces.clear();
         result.missing = true;
      }
      result.lost |= !keepsForm(part->extent, part->pieces);
      const auto taken = trianglesOf(part->pieces);
      allowance -= std::min(allowance, taken);
      used += taken;
   }
   if (can_shrink && (used > ceiling))
   {
      const auto others = used - trianglesOf(largest->pieces);
      auto smaller = settings;
      smaller.budget = ceiling - std::min(ceiling, others);
      auto mesh = quadRemesh(largest->surface, grid, smaller, stop);
      auto remade = mesh ? connectedPieces(*mesh) : std::vector<PolygonMesh>{};
      result.removed += removeRemains(remade, quad).size();
      if (keepsForm(largest->extent, remade))
      {
         largest->pieces = std::move(remade);
      }
      else
      {
         // the large part needs its triangles: the collapsed ones go without
         result.lost = true;
         result.rebuilt = 0;
         for (auto* part : collapsed)
         {
            part->pieces.clear();
         }
      }
   }
   for (const auto& part : parts)
   {
      for (const auto& piece : part.pieces)
      {
         append(result.mesh, piece);
      }
   }
   for (const auto& form : torn_off)
   {
      for (const auto& piece : form.pieces)
      {
         append(result.mesh, piece);
      }
   }
   return result;
}
