#include "core/plateremesh.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <glm/glm.hpp>
#include <map>
#include <numeric>
#include <unordered_map>
#include <vector>
#include "core/gridsurface.h"

namespace
{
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
         const auto there = sampleGrid(grid, middle + direction * 4.f * half);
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

std::expected<PolygonMesh, std::string>
plateRemesh(const DistanceGrid& grid, double thickness, double quad, const QuadRemeshSettings& settings, StopToken stop)
{
   constexpr double thick_share = 0.8;  // the thickened plate is about this share of a quad thick
   const auto distance = static_cast<float>(std::max(0.0, (thick_share * quad - thickness) / 2));
   const auto thick = thickened(grid, distance);
   const Mesh surface = polygonize(thick);
   if (surface.indices.empty())
   {
      return std::unexpected("The thickened plate has no surface.");
   }
   auto mesh = quadRemesh(surface, thick, settings, stop);
   if (!mesh)
   {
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
      return std::unexpected("The plate's rim did not close.");
   }
   return mesh;
}
