#include "core/plateremesh.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <glm/glm.hpp>
#include <limits>
#include <map>
#include <numeric>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "core/gridsurface.h"

namespace
{
uint32_t root(std::vector<uint32_t>& parent, uint32_t v);

/// \brief returns `grid` with its surface pushed out by `distance`, grown by enough cells that the thicker shape
/// still fits. Samples in the new border take the nearest old sample plus the way to it, which is outside anyway.
DistanceGrid thickened(const DistanceGrid& grid, float distance)
{
   const int pad = static_cast<int>(std::ceil(distance / grid.cell_size)) + 3;
   DistanceGrid out;
   out.cell_size = grid.cell_size;
   out.size = grid.size + 2 * pad;
   out.origin = grid.origin - glm::vec3(static_cast<float>(pad) * grid.cell_size);
   out.values.resize(static_cast<size_t>(out.size.x) * out.size.y * out.size.z);
   size_t i = 0;
   for (int z = 0; z < out.size.z; ++z)
   {
      for (int y = 0; y < out.size.y; ++y)
      {
         for (int x = 0; x < out.size.x; ++x, ++i)
         {
            const glm::ivec3 old(x - pad, y - pad, z - pad);
            const glm::ivec3 near = glm::clamp(old, glm::ivec3(0), grid.size - 1);
            const float away = glm::length(glm::vec3(old - near)) * grid.cell_size;
            out.values[i] = grid.at(near.x, near.y, near.z) + away - distance;
         }
      }
   }
   return out;
}

/// \brief returns how many separate pieces the triangle surface has, counting only those with at least a hundredth
/// of its area: specks the sampling leaves do not count.
size_t pieceCount(const Mesh& mesh)
{
   std::vector<uint32_t> parent(mesh.positions.size());
   std::iota(parent.begin(), parent.end(), 0u);
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      for (int k = 1; k < 3; ++k)
      {
         parent[root(parent, mesh.indices[t + k])] = root(parent, mesh.indices[t]);
      }
   }
   std::unordered_map<uint32_t, double> areas;
   double total = 0;
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const auto& a = mesh.positions[mesh.indices[t]];
      const double area = 0.5 * glm::length(glm::cross(mesh.positions[mesh.indices[t + 1]] - a, mesh.positions[mesh.indices[t + 2]] - a));
      areas[root(parent, mesh.indices[t])] += area;
      total += area;
   }
   return static_cast<size_t>(std::ranges::count_if(areas, [&](const auto& piece) { return piece.second >= total / 100; }));
}

/// \brief finds the representative of `v`, shortening the path on the way.
uint32_t root(std::vector<uint32_t>& parent, uint32_t v)
{
   while (parent[v] != v)
   {
      parent[v] = parent[parent[v]];
      v = parent[v];
   }
   return v;
}

/// \brief joins corners closer than `limit`: the rows that the thinner plate squeezes onto one rim edge. Faces lose
/// the repeated corners (a quad with a pair joined becomes a triangle); faces left with fewer than three, and pairs
/// of faces lying back to back on the same corners, go.
void joinClose(PolygonMesh& mesh, float limit)
{
   std::vector<uint32_t> parent(mesh.positions.size());
   std::iota(parent.begin(), parent.end(), 0u);
   auto key = [&](glm::ivec3 c) { return (static_cast<int64_t>(c.x) * 73856093) ^ (static_cast<int64_t>(c.y) * 19349663) ^ (static_cast<int64_t>(c.z) * 83492791); };
   std::unordered_multimap<int64_t, uint32_t> buckets;
   for (uint32_t v = 0; v < mesh.positions.size(); ++v)
   {
      const glm::ivec3 cell(glm::floor(mesh.positions[v] / limit));
      for (int dz = -1; dz <= 1; ++dz)
      {
         for (int dy = -1; dy <= 1; ++dy)
         {
            for (int dx = -1; dx <= 1; ++dx)
            {
               const auto [from, to] = buckets.equal_range(key(cell + glm::ivec3(dx, dy, dz)));
               for (auto it = from; it != to; ++it)
               {
                  if (glm::distance(mesh.positions[it->second], mesh.positions[v]) < limit)
                  {
                     parent[root(parent, v)] = root(parent, it->second);
                  }
               }
            }
         }
      }
      buckets.emplace(key(cell), v);
   }
   std::vector<PolygonFace> faces;
   std::unordered_map<uint64_t, std::vector<size_t>> by_corners;
   for (const auto& face : mesh.faces)
   {
      std::vector<uint32_t> corners;
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         const auto c = root(parent, face.corners[k]);
         if (corners.empty() || (corners.back() != c))
         {
            corners.push_back(c);
         }
      }
      while ((corners.size() > 1) && (corners.front() == corners.back()))
      {
         corners.pop_back();
      }
      if (corners.size() < 3)
      {
         continue;
      }
      PolygonFace joined;
      joined.corners = {corners[0], corners[1], corners[2], corners.size() == 4 ? corners[3] : corners[2]};
      faces.push_back(joined);
   }
   // two faces on the same corners face each other across a squeezed gap: neither is part of the surface
   auto sorted = [](const PolygonFace& face)
   {
      auto c = face.corners;
      std::sort(c.begin(), c.end());
      return c;
   };
   std::vector<bool> drop(faces.size(), false);
   std::map<std::array<uint32_t, 4>, size_t> seen;
   for (size_t f = 0; f < faces.size(); ++f)
   {
      const auto [it, added] = seen.try_emplace(sorted(faces[f]), f);
      if (!added)
      {
         drop[f] = drop[it->second] = true;
      }
   }
   mesh.faces.clear();
   for (size_t f = 0; f < faces.size(); ++f)
   {
      if (!drop[f])
      {
         mesh.faces.push_back(faces[f]);
      }
   }
   mesh.removeUnusedCorners();
}

/// \brief moves each corner onto the zero surface of `grid` in a few short steps along the distance field.
void settle(PolygonMesh& mesh, const DistanceGrid& grid)
{
   for (int step = 0; step < 8; ++step)
   {
      for (auto& p : mesh.positions)
      {
         const auto at = sampleGrid(grid, p);
         if (!at || (glm::dot(at->gradient, at->gradient) < 1e-8f))
         {
            continue;
         }
         const glm::vec3 move = -at->value * at->gradient / glm::dot(at->gradient, at->gradient);
         const float length = glm::length(move);
         p += length > grid.cell_size / 4 ? move * (grid.cell_size / 4 / length) : move;
      }
   }
}
}  // namespace

double plateThickness(const Mesh& surface, const DistanceGrid& grid)
{
   constexpr size_t points = 4000;
   constexpr double plate_share = 0.5, sideways = 0.6;
   const size_t stride = std::max<size_t>(1, surface.positions.size() / points);
   const float step = grid.cell_size / 4;
   std::vector<double> radii;
   size_t seen = 0;
   for (size_t i = 0; i < surface.positions.size(); i += stride)
   {
      ++seen;
      const auto p = surface.positions[i];
      const auto at = sampleGrid(grid, p);
      if (!at || (glm::length(at->gradient) < 1e-6f))
      {
         continue;
      }
      const glm::vec3 n = glm::normalize(at->gradient);
      float radius = 0, depth_at = 0;
      for (float depth = step; depth < 1000.f; depth += step)
      {
         const auto inside = sampleGrid(grid, p - n * depth);
         if (!inside || (-inside->value < radius))
         {
            break;
         }
         radius = -inside->value;
         depth_at = depth;
      }
      if (radius <= 0)
      {
         continue;
      }
      // the middle lies at the depth where the distance peaked; a sampled thin plate peaks lower than half its
      // thickness, so the depth itself is the better measure of the half thickness
      const float half = std::max(radius, depth_at);
      const glm::vec3 middle = p - n * half;
      const glm::vec3 side = glm::normalize(glm::cross(n, std::abs(n.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0)));
      const glm::vec3 other = glm::cross(n, side);
      bool flat = true;
      for (const auto direction : {side, -side, other, -other})
      {
         const auto there = sampleGrid(grid, middle + direction * 2.f * half);
         flat = flat && there && (-there->value >= sideways * radius);
      }
      if (flat)
      {
         radii.push_back(half);
      }
   }
   if (std::getenv("ISOFORM_ADAPTIVE_LOG"))
   {
      auto copy = radii;
      std::ranges::sort(copy);
      std::fprintf(stderr, "PLATECOUNT %zu of %zu median half %.2f\n", radii.size(), seen, copy.empty() ? 0.0 : copy[copy.size() / 2]);
   }
   if (radii.empty() || (static_cast<double>(radii.size()) < plate_share * static_cast<double>(seen)))
   {
      return 0;
   }
   const auto at = radii.begin() + static_cast<std::ptrdiff_t>(radii.size() / 2);
   std::nth_element(radii.begin(), at, radii.end());
   return 2 * *at;
}

namespace
{
/// \brief splits the grid into one grid per separate plate (the panes of a car's glass): each sample belongs to the
/// plate whose inside is nearest, and in each plate's grid the others are pushed away, as far as the way round
/// them from that plate. Specks of the sampling (under a hundredth of the inside) are left out.
std::vector<std::pair<DistanceGrid, double>> splitPlates(const DistanceGrid& grid)
{
   const auto count = grid.values.size();
   const glm::ivec3 size = grid.size;
   auto index = [&](glm::ivec3 c) { return (static_cast<size_t>(c.z) * size.y + c.y) * size.x + c.x; };
   auto inGrid = [&](glm::ivec3 c) { return glm::all(glm::greaterThanEqual(c, glm::ivec3(0))) && glm::all(glm::lessThan(c, size)); };
   const glm::ivec3 steps[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
   auto cellOf = [&](size_t i)
   {
      return glm::ivec3(static_cast<int>(i % size.x), static_cast<int>((i / size.x) % size.y), static_cast<int>(i / (static_cast<size_t>(size.x) * size.y)));
   };
   // the inside of each plate, as connected samples below zero
   constexpr int none = -1;
   std::vector<int> label(count, none);
   std::vector<size_t> sizes;
   std::vector<size_t> queue;
   for (size_t i = 0; i < count; ++i)
   {
      if ((grid.values[i] >= 0) || (label[i] != none))
      {
         continue;
      }
      const int id = static_cast<int>(sizes.size());
      sizes.push_back(0);
      queue.assign(1, i);
      label[i] = id;
      for (size_t q = 0; q < queue.size(); ++q)
      {
         ++sizes[id];
         const auto c = cellOf(queue[q]);
         for (const auto& step : steps)
         {
            const auto n = c + step;
            if (inGrid(n) && (grid.values[index(n)] < 0) && (label[index(n)] == none))
            {
               label[index(n)] = id;
               queue.push_back(index(n));
            }
         }
      }
   }
   size_t inside = 0;
   for (auto n : sizes)
   {
      inside += n;
   }
   std::vector<int> kept;
   for (int id = 0; id < static_cast<int>(sizes.size()); ++id)
   {
      if (sizes[id] * 100 >= inside)
      {
         kept.push_back(id);
      }
   }
   if (kept.size() < 2)
   {
      return {};
   }
   // every outside sample goes to the plate whose inside it reaches first
   queue.clear();
   for (size_t i = 0; i < count; ++i)
   {
      if ((label[i] != none) && (sizes[label[i]] * 100 < inside))
      {
         label[i] = none;  // a speck: its samples go to the nearest plate like outside ones
      }
      if (label[i] != none)
      {
         queue.push_back(i);
      }
   }
   for (size_t q = 0; q < queue.size(); ++q)
   {
      const auto c = cellOf(queue[q]);
      for (const auto& step : steps)
      {
         const auto n = c + step;
         if (inGrid(n) && (label[index(n)] == none))
         {
            label[index(n)] = label[queue[q]];
            queue.push_back(index(n));
         }
      }
   }
   std::vector<std::pair<DistanceGrid, double>> plates;
   for (int id : kept)
   {
      // inside the plate's own region the distance stays; beyond it, the way from the region's border, which is
      // never less than the way to the plate
      DistanceGrid own = grid;
      std::vector<float> reach(count, std::numeric_limits<float>::max());
      queue.clear();
      for (size_t i = 0; i < count; ++i)
      {
         if (label[i] == id)
         {
            reach[i] = grid.values[i];
            queue.push_back(i);
         }
      }
      for (size_t q = 0; q < queue.size(); ++q)
      {
         const auto c = cellOf(queue[q]);
         for (const auto& step : steps)
         {
            const auto n = c + step;
            if (inGrid(n) && (label[index(n)] != id) && (reach[index(n)] > reach[queue[q]] + grid.cell_size))
            {
               reach[index(n)] = std::max(reach[queue[q]], 0.f) + grid.cell_size;
               queue.push_back(index(n));
            }
         }
      }
      for (size_t i = 0; i < count; ++i)
      {
         if (label[i] != id)
         {
            own.values[i] = std::max(std::abs(grid.values[i]), reach[i]);
         }
      }
      plates.emplace_back(std::move(own), static_cast<double>(sizes[id]) / static_cast<double>(inside));
   }
   return plates;
}

std::expected<PolygonMesh, std::string>
onePlate(const DistanceGrid& grid, double thickness, double quad, const QuadRemeshSettings& settings, StopToken stop)
{
   constexpr double thick_share = 0.8;  // the thickened plate is about this share of a quad thick
   // Thickening must not close the gap between two plates (two windows either side of a pillar): the surface keeps
   // its count of pieces, or the plate is thickened less.
   const auto form = pieceCount(polygonize(grid));
   auto distance = static_cast<float>(std::max(0.0, (thick_share * quad - thickness) / 2));
   DistanceGrid thick;
   Mesh surface;
   for (int attempt = 0;; ++attempt)
   {
      thick = thickened(grid, distance);
      surface = polygonize(thick);
      if (std::getenv("ISOFORM_ADAPTIVE_LOG")) std::fprintf(stderr, "THICKEN quad %.1f distance %.1f pieces %zu vs %zu\n", quad, distance, pieceCount(surface), form);
      if ((pieceCount(surface) == form) || (attempt == 3))
      {
         break;
      }
      distance /= 2;
   }
   if (surface.indices.empty())
   {
      return std::unexpected("The thickened plate has no surface.");
   }
   // The thickened plate's two sides would look like hard edges along its rim; its corners are moved back onto the
   // plate below instead.
   auto plate_settings = settings;
   plate_settings.settle = false;
   auto mesh = quadRemesh(surface, thick, plate_settings, stop);
   if (!mesh)
   {
      if (std::getenv("ISOFORM_ADAPTIVE_LOG")) std::fprintf(stderr, "PLATEFAIL %s\n", mesh.error().c_str());
      return mesh;
   }
   // back by the same distance along the normal: the faces land on the plate's faces, the rim's middle on its rim
   for (auto& p : mesh->positions)
   {
      const auto at = sampleGrid(thick, p);
      if (at && (glm::length(at->gradient) > 1e-6f))
      {
         p -= glm::normalize(at->gradient) * (distance + at->value);
      }
   }
   joinClose(*mesh, static_cast<float>(std::min(thickness / 3, quad / 10)));
   settle(*mesh, grid);
   if (!mesh->triangulate().isWatertight() || !std::ranges::all_of(mesh->faces, [&](const auto& face) { return isWellShaped(mesh->positions, face); }))
   {
      if (std::getenv("ISOFORM_ADAPTIVE_LOG")) std::fprintf(stderr, "PLATEFAIL rim\n");
      return std::unexpected("The plate's rim did not close.");
   }
   return mesh;
}
}  // namespace

std::expected<PolygonMesh, std::string>
plateRemesh(const DistanceGrid& grid, double thickness, double quad, const QuadRemeshSettings& settings, StopToken stop)
{
   const auto plates = splitPlates(grid);
   if (plates.empty())
   {
      return onePlate(grid, thickness, quad, settings, stop);
   }
   // each pane on its own, so thickening one never reaches the next
   PolygonMesh all;
   for (const auto& [plate, share] : plates)
   {
      auto own = settings;
      own.budget = std::max<size_t>(8, static_cast<size_t>(static_cast<double>(settings.budget) * share));
      auto mesh = onePlate(plate, thickness, quad, own, stop);
      if (!mesh)
      {
         return mesh;
      }
      const auto offset = static_cast<uint32_t>(all.positions.size());
      all.positions.insert(all.positions.end(), mesh->positions.begin(), mesh->positions.end());
      for (auto face : mesh->faces)
      {
         for (auto& corner : face.corners)
         {
            corner += offset;
         }
         all.faces.push_back(face);
      }
   }
   return all;
}
