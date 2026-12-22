#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include "check.h"
#include "core/quadband.h"

TEST_CASE(planarQuadBandReplacesFansWithoutOpeningTheBore)
{
   constexpr uint32_t n = 16;
   PolygonMesh plate;
   std::array<uint32_t, n> outer{}, inner{};
   for (float z : {1.f, -1.f})
   {
      for (float radius : {5.f, 3.f})
      {
         for (uint32_t i = 0; i < n; ++i)
         {
            float a = glm::radians(360.f * i / n);
            plate.positions.push_back({radius * std::cos(a), radius * std::sin(a), z});
         }
      }
   }
   for (uint32_t i = 0; i < n; ++i)
   {
      const auto j = (i + 1) % n;
      outer[i] = i;
      inner[i] = n + i;
      plate.faces.push_back({{2 * n + i, 3 * n + i, 3 * n + j, 2 * n + j}});
      plate.faces.push_back({{i, 2 * n + i, 2 * n + j, j}});
      plate.faces.push_back({{n + i, n + j, 3 * n + j, 3 * n + i}});
   }
   auto fans = plate;
   for (uint32_t i = 0; i < n; ++i)
   {
      const auto j = (i + 1) % n;
      const std::array<uint32_t, 4> cell{i, j, n + j, n + i};
      const auto centre = static_cast<uint32_t>(fans.positions.size());
      glm::vec3 p(0);
      for (auto id : cell)
      {
         p += fans.positions[id] * 0.25f;
      }
      fans.positions.push_back(p);
      for (int k = 0; k < 4; ++k)
      {
         fans.faces.push_back({{cell[k], cell[(k + 1) % 4], centre, centre}});
      }
   }
   const auto source = fans.triangulate();
   CHECK(source.isWatertight());
   const auto patches = findPlanarBands(source);
   CHECK(patches.size() == 2);
   for (const auto& patch : patches)
   {
      if (patch.triangles.size() != 4 * n)
      {
         continue;
      }
      CHECK(std::is_permutation(outer.begin(), outer.end(), patch.outer.begin(), patch.outer.end()));
      CHECK(std::is_permutation(inner.begin(), inner.end(), patch.inner.begin(), patch.inner.end()));
      auto automatic = source;
      automatic.indices.resize(3 * 6 * n);
      for (auto face : patch.faces)
      {
         auto [a, b, c, d] = face.corners;
         automatic.indices.insert(automatic.indices.end(), {a, b, c, a, c, d});
      }
      CHECK(automatic.isWatertight());
      CHECK(std::abs(automatic.volume() - source.volume()) < 1.e-4);
   }
   CHECK(std::count_if(patches.begin(), patches.end(), [](const auto& p) { return p.triangles.size() == 4 * n; }) == 1);
   auto open = source;
   open.indices.resize(open.indices.size() - 3);
   CHECK(findPlanarBands(open).empty());
   auto reversed = source;
   std::swap(reversed.indices[0], reversed.indices[1]);
   CHECK(findPlanarBands(reversed).empty());
   std::rotate(inner.begin(), inner.begin() + 5, inner.end());
   const auto aligned = planarQuadBand(plate.positions, outer, inner, 2 * n);
   std::reverse(inner.begin(), inner.end());
   const auto band = planarQuadBand(plate.positions, outer, inner, 2 * n);
   CHECK(band && aligned && *band == *aligned && band->size() == n);
   if (!band || band->size() != n)
   {
      return;
   }
   for (uint32_t i = 0; i < n; ++i)
   {
      const auto& face = (*band)[i];
      CHECK(face.quad() && face.corners[0] == i && face.corners[3] == n + i);
      CHECK(face.corners[2] == (*band)[(i + 1) % n].corners[3]);
   }
   plate.faces.insert(plate.faces.end(), band->begin(), band->end());
   auto rebuilt = plate.triangulate();
   CHECK(rebuilt.isWatertight());
   CHECK(rebuilt.volume() > 0 && std::abs(rebuilt.volume() - source.volume()) < 1.e-4);
   CHECK(rebuilt.triangleCount() + 2 * n == source.triangleCount());
   CHECK(rebuilt.positions.size() + n == source.positions.size());
}

TEST_CASE(planarQuadBandRejectsAmbiguousOrOverBudgetPatches)
{
   std::vector<glm::vec3> p{{-3, -3, 0}, {3, -3, 0}, {3, 3, 0}, {-3, 3, 0}, {-2, -2, 0}, {2, -2, 0}, {2, 2, 0}, {-2, 2, 0}};
   std::array<uint32_t, 4> outer{0, 1, 2, 3}, inner{4, 5, 6, 7};
   CHECK(planarQuadBand(p, outer, inner, 8).has_value());
   CHECK(!planarQuadBand(p, outer, inner, 7));
   CHECK(!planarQuadBand(p, outer, std::span(inner).first(3), 8));
   CHECK(!planarQuadBand(p, inner, outer, 8));
   for (auto invalid : {std::array<uint32_t, 4>{4, 6, 5, 7}, std::array<uint32_t, 4>{4, 5, 6, 4}, std::array<uint32_t, 4>{4, 5, 6, 8}})
   {
      CHECK(!planarQuadBand(p, outer, invalid, 8));
   }
   p[4].z = 0.1f;
   CHECK(!planarQuadBand(p, outer, inner, 8));
   p[4] = {-3, -2, 0};
   CHECK(!planarQuadBand(p, outer, inner, 8));
}
