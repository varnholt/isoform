#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>

#include "asset/uvunwrap.h"
#include "check.h"

namespace
{
/// a closed latitude/longitude sphere, so the unwrap has to cut seams
Mesh sphere(int rings, int segments)
{
   Mesh mesh;
   mesh.positions.emplace_back(0.f, 0.f, 10.f);
   for (int r = 1; r < rings; ++r)
   {
      const auto theta = glm::pi<float>() * static_cast<float>(r) / static_cast<float>(rings);
      for (int s = 0; s < segments; ++s)
      {
         const auto phi = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(segments);
         mesh.positions.emplace_back(
            10.f * std::sin(theta) * std::cos(phi), 10.f * std::sin(theta) * std::sin(phi), 10.f * std::cos(theta)
         );
      }
   }
   mesh.positions.emplace_back(0.f, 0.f, -10.f);
   const auto bottom = static_cast<uint32_t>(mesh.positions.size() - 1);
   auto at = [segments](int ring, int s) { return static_cast<uint32_t>(1 + (ring - 1) * segments + (s % segments)); };
   for (int s = 0; s < segments; ++s)
   {
      mesh.indices.insert(mesh.indices.end(), {0u, at(1, s), at(1, s + 1)});
      for (int r = 1; r + 1 < rings; ++r)
      {
         mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r + 1, s), at(r + 1, s + 1)});
         mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r + 1, s + 1), at(r, s + 1)});
      }
      mesh.indices.insert(mesh.indices.end(), {at(rings - 1, s), bottom, at(rings - 1, s + 1)});
   }
   return mesh;
}

float cross2(glm::vec2 a, glm::vec2 b)
{
   return a.x * b.y - a.y * b.x;
}
}  // namespace

// Baked textures are only usable when no texel belongs to two places on the surface.
TEST_CASE(unwrapped_charts_do_not_overlap)
{
   const auto mesh = sphere(16, 24);
   std::string error;
   const auto unwrapped = unwrapUvs(mesh, UvUnwrapOptions{.resolution = 256, .padding = 2}, error);
   CHECK(unwrapped.has_value());
   if (!unwrapped)
   {
      return;
   }
   CHECK(unwrapped->indices.size() == mesh.indices.size());
   CHECK(unwrapped->positions.size() >= mesh.positions.size());  // seams split vertices
   CHECK(unwrapped->chart_count >= 2);

   constexpr int grid = 512;
   std::vector<int> owner(grid * grid, -1);
   int overlaps = 0;
   for (size_t t = 0; t < unwrapped->indices.size() / 3; ++t)
   {
      const auto a = unwrapped->uvs[unwrapped->indices[3 * t]];
      const auto b = unwrapped->uvs[unwrapped->indices[3 * t + 1]];
      const auto c = unwrapped->uvs[unwrapped->indices[3 * t + 2]];
      for (const auto& uv : {a, b, c})
      {
         CHECK(uv.x >= 0.f && uv.x <= 1.f && uv.y >= 0.f && uv.y <= 1.f);
      }
      const auto area = cross2(b - a, c - a);
      if (std::abs(area) < 1e-12f)
      {
         continue;
      }
      for (int y = 0; y < grid; ++y)
      {
         for (int x = 0; x < grid; ++x)
         {
            const glm::vec2 p((static_cast<float>(x) + 0.5f) / grid, (static_cast<float>(y) + 0.5f) / grid);
            const auto w0 = cross2(b - p, c - p) / area;
            const auto w1 = cross2(c - p, a - p) / area;
            const auto w2 = 1.f - w0 - w1;
            constexpr float inside = 1e-4f;
            if (w0 > inside && w1 > inside && w2 > inside)
            {
               auto& cell = owner[y * grid + x];
               overlaps += (cell >= 0) ? 1 : 0;
               cell = static_cast<int>(t);
            }
         }
      }
   }
   CHECK(overlaps == 0);
}
