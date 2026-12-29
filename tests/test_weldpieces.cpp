#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <tuple>
#include "check.h"
#include "core/marchingtetrahedra.h"
#include "core/meshmetrics.h"
#include "core/weldpieces.h"

namespace
{
DistanceGrid sampled(const std::function<float(glm::vec3)>& distance, glm::vec3 low, glm::vec3 high, float step)
{
   DistanceGrid grid;
   grid.cell_size = step;
   grid.origin = low;
   grid.size = glm::ivec3((high - low) / step) + 1;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            grid.values.push_back(distance(low + step * glm::vec3(x, y, z)));
         }
      }
   }
   return grid;
}

float slab(glm::vec3 p)
{
   // a 24 x 24 x 4 mm plate standing on z = 0
   const auto q = glm::abs(p - glm::vec3(0, 0, 2)) - glm::vec3(12, 12, 2);
   return glm::length(glm::max(q, 0.f)) + std::min(std::max({q.x, q.y, q.z}), 0.f);
}

float peg(glm::vec3 p)
{
   // a round peg from z = 2, inside the plate, to z = 8, poking 4 mm out of its top
   const glm::vec2 d(glm::length(glm::vec2(p)) - 3.f, std::abs(p.z - 5.f) - 3.f);
   return std::min(std::max(d.x, d.y), 0.f) + glm::length(glm::max(d, 0.f));
}

/// \brief the 24 x 24 x 4 mm plate as an even grid of 1 mm quads, as the quad remesher would cover it.
PolygonMesh plateMesh()
{
   constexpr glm::ivec3 cells(24, 24, 4);
   PolygonMesh mesh;
   std::map<std::tuple<int, int, int>, uint32_t> corners;
   const auto corner = [&](glm::ivec3 c)
   {
      const auto [it, added] = corners.try_emplace({c.x, c.y, c.z}, static_cast<uint32_t>(mesh.positions.size()));
      if (added)
      {
         mesh.positions.emplace_back(c.x - 12.f, c.y - 12.f, static_cast<float>(c.z));
      }
      return it->second;
   };
   for (int axis = 0; axis < 3; ++axis)
   {
      const int u = (axis + 1) % 3, v = (axis + 2) % 3;
      for (int side = 0; side < 2; ++side)
      {
         for (int i = 0; i < cells[u]; ++i)
         {
            for (int j = 0; j < cells[v]; ++j)
            {
               glm::ivec3 c[4];
               const int du[4] = {0, 1, 1, 0}, dv[4] = {0, 0, 1, 1};
               for (int k = 0; k < 4; ++k)
               {
                  c[k][axis] = side * cells[axis];
                  c[k][u] = i + du[k];
                  c[k][v] = j + dv[k];
               }
               PolygonFace face{{corner(c[0]), corner(c[1]), corner(c[2]), corner(c[3])}};
               if (!side)
               {
                  std::swap(face.corners[1], face.corners[3]);  // facing out of the low side
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }
   return mesh;
}

/// \brief the peg, 16 corners round with a ring every half millimetre, as the quad remesher would cover it. With
/// `rings` = false only its two rims are kept, as on an exact cylinder.
PolygonMesh pegMesh(bool rings = true)
{
   constexpr int segments = 16;
   const int steps = rings ? 12 : 1;
   PolygonMesh mesh;
   const auto at = [&](int ring, int i) { return static_cast<uint32_t>(ring * segments + (i % segments)); };
   for (int ring = 0; ring <= steps; ++ring)
   {
      for (int i = 0; i < segments; ++i)
      {
         const float angle = 6.2831853f * i / segments;
         mesh.positions.emplace_back(3.f * std::cos(angle), 3.f * std::sin(angle), 2.f + 6.f * ring / steps);
      }
   }
   for (int ring = 0; ring < steps; ++ring)
   {
      for (int i = 0; i < segments; ++i)
      {
         mesh.faces.push_back({{at(ring, i), at(ring, i + 1), at(ring + 1, i + 1), at(ring + 1, i)}});
      }
   }
   for (const int ring : {0, steps})
   {
      const auto centre = static_cast<uint32_t>(mesh.positions.size());
      mesh.positions.emplace_back(0.f, 0.f, 2.f + 6.f * ring / steps);
      for (int i = 0; i < segments; ++i)
      {
         mesh.faces.push_back(
            ring ? PolygonFace{{at(ring, i), at(ring, i + 1), centre, centre}} : PolygonFace{{at(ring, i + 1), at(ring, i), centre, centre}}
         );
      }
   }
   return mesh;
}
}  // namespace

TEST_CASE(weldingJoinsAPegToAPlateWithClosedQuads)
{
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const auto plate = plateMesh();
   const auto stick = pegMesh();
   const WeldPiece a{1, plate, SolidField::of(slab_grid)}, b{2, stick, SolidField::of(peg_grid)};
   const auto welded = weldOverlap(a, b);
   CHECK(welded.has_value());
   if (!welded)
   {
      return;
   }
   const auto triangles = welded->triangulate();
   CHECK(triangles.isWatertight());
   const auto quads = std::ranges::count_if(welded->faces, [](const PolygonFace& face) { return face.quad(); });
   CHECK(quads * 10 >= static_cast<long long>(welded->faces.size()) * 9);
   // One closed surface: the peg's foot inside the plate is gone, so the volume is the union's, not the sum.
   const double expected = plate.triangulate().volume() + stick.triangulate().volume() * 4.0 / 6.0;
   CHECK(std::abs(triangles.volume() - expected) < 0.03 * expected);
}

TEST_CASE(weldingRefusesToSquashAPegWithoutRings)
{
   // An exact cylinder has corners only on its rims. Its whole side lies partly inside the plate and would be
   // cut away; the weld must leave the two pieces as they are instead of bridging the plate to the peg's top.
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const WeldPiece a{1, plateMesh(), SolidField::of(slab_grid)}, b{2, pegMesh(false), SolidField::of(peg_grid)};
   CHECK(!weldOverlap(a, b).has_value());
}

TEST_CASE(takingAPegOutOfAPlateLeavesAClosedPocket)
{
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const auto plate = plateMesh();
   const auto stick = pegMesh();
   const WeldPiece a{1, plate, SolidField::of(slab_grid)}, b{2, stick, SolidField::of(peg_grid)};
   const auto pocketed = weldOverlap(a, complement(b), Join::Intersect);
   CHECK(pocketed.has_value());
   if (!pocketed)
   {
      return;
   }
   const auto triangles = pocketed->triangulate();
   CHECK(triangles.isWatertight());
   // the plate less the part of the peg inside it
   const double expected = plate.triangulate().volume() - stick.triangulate().volume() * 2.0 / 6.0;
   CHECK(std::abs(triangles.volume() - expected) < 0.03 * expected);
}
