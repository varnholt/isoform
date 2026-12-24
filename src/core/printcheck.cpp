#include "core/printcheck.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vector_relational.hpp>
#include <numeric>

namespace
{
constexpr int wall_steps = 32;
constexpr int enter_steps = 8;
constexpr float plate_margin_cells = 0.75f;  // vertices this close to the lowest point rest on the plate
constexpr float outside = 1e6f;
constexpr float graze_cells = 0.5f;  // shorter wall measurements count as a ray grazing an edge
constexpr float graze_share = 0.05f;
constexpr float min_region_area_mm2 = 1e-3f;  // slivers where a patch only touches a corner

/// \brief the grid's value at p, interpolated between its eight neighbours; far outside the grid, outside.
float sampleAt(const DistanceGrid& grid, const glm::vec3& p)
{
   const glm::vec3 cell = (p - grid.origin) / grid.cell_size;
   const glm::ivec3 base(glm::floor(cell));
   if (glm::any(glm::lessThan(base, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(base + 1, grid.size)))
   {
      return outside;
   }
   const glm::vec3 f = cell - glm::vec3(base);
   float result = 0.0f;
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::ivec3 offset(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1);
      const glm::vec3 weight = glm::mix(1.0f - f, f, glm::vec3(offset));
      result += weight.x * weight.y * weight.z * grid.at(base.x + offset.x, base.y + offset.y, base.z + offset.z);
   }
   return result;
}

/// \brief joins triangles that share a vertex into patches (union-find over vertex indices).
struct Patches
{
   std::vector<std::uint32_t> parent;

   explicit Patches(std::size_t count) : parent(count)
   {
      std::iota(parent.begin(), parent.end(), 0u);
   }

   std::uint32_t root(std::uint32_t i)
   {
      while (parent[i] != i)
      {
         parent[i] = parent[parent[i]];
         i = parent[i];
      }
      return i;
   }

   void join(std::uint32_t a, std::uint32_t b)
   {
      parent[root(a)] = root(b);
   }
};

/// \brief the patches of the flagged triangles as regions, largest first.
std::vector<printcheck::Region> regions(const Mesh& mesh, const std::vector<float>& value, const std::vector<bool>& flagged)
{
   Patches patches(mesh.positions.size());
   const auto triangles = mesh.triangleCount();
   for (std::size_t t = 0; t < triangles; ++t)
   {
      if (flagged[t])
      {
         patches.join(mesh.indices[3 * t], mesh.indices[3 * t + 1]);
         patches.join(mesh.indices[3 * t], mesh.indices[3 * t + 2]);
      }
   }
   std::vector<printcheck::Region> result;
   std::vector<int> region_of(mesh.positions.size(), -1);
   for (std::size_t t = 0; t < triangles; ++t)
   {
      if (!flagged[t])
      {
         continue;
      }
      const auto root = patches.root(mesh.indices[3 * t]);
      const glm::vec3 a = mesh.positions[mesh.indices[3 * t]];
      const glm::vec3 b = mesh.positions[mesh.indices[3 * t + 1]];
      const glm::vec3 c = mesh.positions[mesh.indices[3 * t + 2]];
      const float area = 0.5f * glm::length(glm::cross(b - a, c - a));
      if (region_of[root] < 0)
      {
         region_of[root] = static_cast<int>(result.size());
         result.push_back({0.0f, glm::vec3(0.0f), a, a, value[t]});
      }
      auto& region = result[static_cast<std::size_t>(region_of[root])];
      region.area_mm2 += area;
      region.centre += area * (a + b + c) / 3.0f;
      region.low = glm::min(region.low, glm::min(a, glm::min(b, c)));
      region.high = glm::max(region.high, glm::max(a, glm::max(b, c)));
      region.thinnest_mm = std::min(region.thinnest_mm, value[t]);
   }
   std::erase_if(result, [](const auto& region) { return region.area_mm2 < min_region_area_mm2; });
   for (auto& region : result)
   {
      region.centre /= region.area_mm2;
   }
   std::ranges::sort(result, [](const auto& x, const auto& y) { return x.area_mm2 > y.area_mm2; });
   return result;
}
}  // namespace

namespace printcheck
{
bool isOverhang(const glm::vec3& n, float overhang_degrees)
{
   return -n.z > std::sin(glm::radians(overhang_degrees));
}

float wallThickness(const DistanceGrid& grid, const glm::vec3& p, const glm::vec3& n, float limit)
{
   // the same march as printWallThickness in shaders/printcheck.glsl, on the sampled field
   const float min_step = std::max(limit / wall_steps, 0.1f * grid.cell_size);
   float s = 0.0f;
   for (int i = 0; i < enter_steps; ++i)
   {
      const float d = sampleAt(grid, p - n * s);
      if (d < 0.0f)
      {
         break;
      }
      s += std::max(d, 0.1f * min_step);
   }
   const float entered = s;
   for (int i = 0; i < 4 * wall_steps; ++i)
   {
      const float d = sampleAt(grid, p - n * s);
      if (d >= 0.0f)
      {
         return s - entered;
      }
      if (s - entered >= limit)
      {
         break;
      }
      s += std::max(-d, min_step);
   }
   return limit;
}

Report check(const Mesh& mesh, const DistanceGrid& grid, const Limits& limits)
{
   Report report;
   if (mesh.positions.empty())
   {
      return report;
   }
   report.plate_z = std::ranges::min(mesh.positions, {}, [](const glm::vec3& p) { return p.z; }).z;
   const float plate_margin = plate_margin_cells * grid.cell_size;
   const float graze = std::max(graze_cells * grid.cell_size, graze_share * limits.min_wall_mm);
   const auto triangles = mesh.triangleCount();
   std::vector<bool> overhang(triangles, false);
   std::vector<bool> thin(triangles, false);
   std::vector<float> thickness(triangles, limits.min_wall_mm);
   const std::vector<float> no_value(triangles, 0.0f);
   for (std::size_t t = 0; t < triangles; ++t)
   {
      const glm::vec3 a = mesh.positions[mesh.indices[3 * t]];
      const glm::vec3 b = mesh.positions[mesh.indices[3 * t + 1]];
      const glm::vec3 c = mesh.positions[mesh.indices[3 * t + 2]];
      const glm::vec3 normal = glm::cross(b - a, c - a);
      const float length = glm::length(normal);
      if (length <= 0.0f)
      {
         continue;
      }
      const float area = 0.5f * length;
      const glm::vec3 n = normal / length;
      report.surface_area_mm2 += area;
      const bool on_plate = std::max({a.z, b.z, c.z}) <= report.plate_z + plate_margin;
      overhang[t] = !on_plate && isOverhang(n, limits.overhang_degrees);
      thickness[t] = wallThickness(grid, (a + b + c) / 3.0f, n, limits.min_wall_mm);
      // a ray that leaves at once grazed along an edge; walls thinner than the grid cannot be resolved
      thin[t] = (thickness[t] < limits.min_wall_mm) && (thickness[t] >= graze);
      report.overhang_area_mm2 += overhang[t] ? area : 0.0f;
      report.thin_area_mm2 += thin[t] ? area : 0.0f;
   }
   report.overhangs = regions(mesh, no_value, overhang);
   report.thin_walls = regions(mesh, thickness, thin);
   return report;
}
}  // namespace printcheck
