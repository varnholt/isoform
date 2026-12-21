#include "core/printlayout.h"
#include "core/stlwriter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <utility>

namespace printing
{
std::vector<Scene> sources(const Scene& scene, const NodeLibrary& library)
{
   std::vector<Scene> result;
   for (const auto& child : scene.root().children)
   {
      // a group of nothing but lights or hidden shapes would be a part without a surface
      if (!hasVisibleGeometry(child))
      {
         continue;
      }
      const auto* op = library.find(child.operation.type_id);
      if (result.empty() || !op || op->mode == BooleanMode::Union)
      {
         result.emplace_back();
         result.back().root().children.push_back(child);
      }
      else
      {
         for (auto& part : result)
         {
            part.root().children.push_back(child);
         }
      }
   }
   return result;
}

namespace
{
constexpr float gap = 3.0f;
constexpr float slope = 0.70710678f;  // 45 degrees from vertical

// Estimate the thickness of runs through the solid by interpolating both zero crossings.
// Ignore isolated grazing samples unless the neighbouring parallel lines are also solid.
float thinSpan(const DistanceGrid& grid)
{
   auto shortest = std::numeric_limits<float>::max();
   for (int axis = 0; axis < 3; ++axis)
   {
      const int u = (axis + 1) % 3, v = (axis + 2) % 3;
      glm::ivec3 p(0);
      const auto value = [&](glm::ivec3 at) { return grid.at(at.x, at.y, at.z); };
      for (p[u] = 1; p[u] < grid.size[u] - 1; ++p[u])
      {
         for (p[v] = 1; p[v] < grid.size[v] - 1; ++p[v])
         {
            float last = 0, start = 0;
            bool surrounded = false;
            for (p[axis] = 0; p[axis] < grid.size[axis]; ++p[axis])
            {
               const auto d = value(p);
               if ((d < 0) != (last < 0))
               {
                  const float hit = p[axis] - 1 + last / (last - d);
                  if (d < 0)
                  {
                     start = hit;
                     surrounded = false;
                  }
                  else if (surrounded)
                  {
                     shortest = std::min(shortest, (hit - start) * grid.cell_size);
                  }
               }
               if (d < 0 && !surrounded)
               {
                  glm::ivec3 a(0), b(0);
                  a[u] = 1;
                  b[v] = 1;
                  surrounded = value(p + a) < 0 && value(p - a) < 0 && value(p + b) < 0 && value(p - b) < 0;
               }
               last = d;
            }
         }
      }
   }
   return shortest;
}

// Score the six axis-aligned builds. Prefer flat area touching the bed, breaking
// ties by the least steep downward area away from the bed.
void orient(Part& part, const Settings& settings)
{
   auto& mesh = part.mesh;
   auto lo = mesh.positions.front(), hi = lo;
   for (auto p : mesh.positions)
   {
      lo = glm::min(lo, p);
      hi = glm::max(hi, p);
   }
   const auto extent = hi - lo;
   std::array<double, 6> contact{}, overhang{};
   for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
   {
      const auto a = mesh.positions[mesh.indices[i]], b = mesh.positions[mesh.indices[i + 1]], c = mesh.positions[mesh.indices[i + 2]];
      const auto normal = glm::cross(b - a, c - a);
      const float area = glm::length(normal) * 0.5f;
      if (area <= 0)
      {
         continue;
      }
      for (int axis = 0; axis < 3; ++axis)
      {
         const float facing = normal[axis] / (2 * area);
         if (std::abs(facing) < slope)
         {
            continue;
         }
         const int index = axis * 2 + (facing > 0);
         const float depth =
            facing > 0 ? hi[axis] - std::min({a[axis], b[axis], c[axis]}) : std::max({a[axis], b[axis], c[axis]}) - lo[axis];
         if (depth < 0.05f && std::abs(facing) > 0.995f)
         {
            contact[index] += area;
         }
         else if (depth > settings.resolution * 1.5f)
         {
            overhang[index] += area;
         }
      }
   }
   int best = 4;
   bool fits = false;
   for (int i = 0; i < 6; ++i)
   {
      const auto x = extent[(i / 2 + 1) % 3], y = extent[(i / 2 + 2) % 3];
      const bool valid =
         std::max(x, y) <= std::max(settings.bed.x, settings.bed.y) && std::min(x, y) <= std::min(settings.bed.x, settings.bed.y);
      if ((valid && !fits) ||
          (valid == fits && (contact[i] > contact[best] || (contact[i] == contact[best] && overhang[i] < overhang[best]))))
      {
         best = i;
         fits = valid;
      }
   }
   const int z = best / 2, x = (z + 1) % 3, y = (z + 2) % 3;
   part.size = {extent[x], extent[y], extent[z]};
   for (auto& p : mesh.positions)
   {
      p = {p[x] - lo[x], best % 2 ? hi[y] - p[y] : p[y] - lo[y], best % 2 ? hi[z] - p[z] : p[z] - lo[z]};
   }
   if (!fits)
   {
      part.error = "Larger than the plate in every tested orientation.";
   }
   if (contact[best] < 1.0)
   {
      part.warnings.emplace_back("Small bed contact. Consider a brim.");
   }
   if (overhang[best] > 1.0)
   {
      part.warnings.emplace_back("Overhangs above 45 degrees may need supports.");
   }
}
}  // namespace

Part prepare(std::string name, const DistanceGrid& grid, const Settings& settings)
{
   Part part;
   part.name = std::move(name);
   // The ordinary polygonizer caps the edges of an open field. For printing that
   // would silently turn an infinite plane or a clipped model into a different part.
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            const auto d = grid.at(x, y, z);
            if (!std::isfinite(d) || (d <= 0 && (!x || !y || !z || x == grid.size.x - 1 || y == grid.size.y - 1 || z == grid.size.z - 1)))
            {
               part.error = "Invalid distance or surface touching the sampling boundary.";
               return part;
            }
         }
      }
   }
   part.mesh = polygonize(grid);
   if (part.mesh.indices.empty())
   {
      part.error = "No mesh. Reduce the sampling step or check the cuts.";
   }
   else if (!part.mesh.isWatertight())
   {
      part.error = "Mesh is not watertight. Check the geometry.";
   }
   else
   {
      orient(part, settings);
      const float span = std::min(thinSpan(grid), std::min({part.size.x, part.size.y, part.size.z}));
      if (span < settings.wall)
      {
         part.warnings.emplace_back("Possible wall below the minimum thickness.");
      }
      if (span < settings.nozzle)
      {
         part.warnings.emplace_back("Possible detail smaller than the nozzle.");
      }
   }
   return part;
}

int arrange(std::vector<Part>& parts, glm::vec2 bed)
{
   struct Row
   {
      float x, y, height;
      int plate;
   };
   std::vector<Row> rows;
   std::vector<float> used;
   std::stable_sort(
      parts.begin(), parts.end(), [](const Part& a, const Part& b) { return std::max(a.size.x, a.size.y) > std::max(b.size.x, b.size.y); }
   );
   for (auto& part : parts)
   {
      part.plate = -1;
      if (!part.error.empty())
      {
         continue;
      }
      auto place = [&](Row& row, bool turn)
      {
         if (turn)
         {
            for (auto& p : part.mesh.positions)
            {
               p = {part.size.y - p.y, p.x, p.z};
            }
            std::swap(part.size.x, part.size.y);
         }
         part.plate = row.plate;
         part.offset = {row.x, row.y};
         row.x += part.size.x + gap;
      };
      for (auto& row : rows)
      {
         if (row.x + part.size.x <= bed.x && part.size.y <= row.height)
         {
            place(row, false);
         }
         else if (row.x + part.size.y <= bed.x && part.size.x <= row.height)
         {
            place(row, true);
         }
         if (part.plate >= 0)
         {
            break;
         }
      }
      if (part.plate >= 0)
      {
         continue;
      }
      bool turn = part.size.y > part.size.x;
      if ((turn ? part.size.y : part.size.x) > bed.x)
      {
         turn = !turn;
      }
      const float h = turn ? part.size.x : part.size.y;
      if (h > bed.y || (turn ? part.size.y : part.size.x) > bed.x)
      {
         part.error = "Part exceeds the plate.";
         continue;
      }
      auto it = std::find_if(used.begin(), used.end(), [&](float y) { return y + h <= bed.y; });
      if (it == used.end())
      {
         used.push_back(0);
         it = used.end() - 1;
      }
      rows.push_back({0, *it, h, static_cast<int>(it - used.begin())});
      *it += h + gap;
      place(rows.back(), turn);
   }
   return static_cast<int>(used.size());
}

bool exportParts(const std::filesystem::path& directory, const std::vector<Part>& parts, std::string& error)
{
   if (parts.empty() || std::any_of(parts.begin(), parts.end(), [](const Part& p) { return p.plate < 0 || !p.error.empty(); }))
   {
      error = "Resolve unplaced parts before exporting.";
      return false;
   }
   std::error_code ec;
   if (!std::filesystem::create_directory(directory, ec))
   {
      error = "Choose a new folder name under an existing writable directory.";
      return false;
   }
   for (std::size_t i = 0; i < parts.size(); ++i)
   {
      const auto& part = parts[i];
      auto mesh = part.mesh;
      for (auto& p : mesh.positions)
      {
         p += glm::vec3(part.offset, 0);
      }
      const auto filename = "plate-" + std::to_string(part.plate + 1) + "-part-" + std::to_string(i + 1) + ".stl";
      if (!writeStl(directory / filename, mesh, error))
      {
         return false;
      }
   }
   return true;
}
}  // namespace printing
