#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <glm/glm.hpp>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include "check.h"
#include "core/marchingtetrahedra.h"
#include "core/meshmetrics.h"
#include "core/refinemesh.h"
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

namespace
{
size_t triangleCount(const PolygonMesh& mesh)
{
   return static_cast<size_t>(std::ranges::count_if(mesh.faces, [](const PolygonFace& face) { return !face.quad(); }));
}
}  // namespace

TEST_CASE(weldingBridgesThePegAndThePlateWithQuadsOnly)
{
   // The plate's opening around the peg has more corners than the peg's ring. The weld adds corners to the peg's
   // ring until both match, so the seam is quads only: the only triangles left are the peg's own top cap fan.
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const auto stick = pegMesh();
   const WeldPiece a{1, plateMesh(), SolidField::of(slab_grid)}, b{2, stick, SolidField::of(peg_grid)};
   const auto welded = weldOverlap(a, b);
   CHECK(welded.has_value());
   if (!welded)
   {
      return;
   }
   std::printf("    seam: %zu faces, %zu triangles\n", welded->faces.size(), triangleCount(*welded));
   CHECK(triangleCount(*welded) == 16);
   CHECK(welded->triangulate().isWatertight());
}

TEST_CASE(weldingCutsRingsIntoAPegWithoutRingsInsteadOfSquashingIt)
{
   // An exact cylinder has corners only on its rims, so its whole side would be cut away by the plate. The weld
   // first cuts the peg near the plate as fine as the plate's quads and then joins it like a ringed peg: closed,
   // the union's volume, and no corner off both surfaces (a squashed side would bridge the plate to the peg's top).
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const auto plate = plateMesh();
   const auto stick = pegMesh(false);
   const WeldPiece a{1, plate, SolidField::of(slab_grid)}, b{2, stick, SolidField::of(peg_grid)};
   const auto welded = weldOverlap(a, b);
   CHECK(welded.has_value());
   if (!welded)
   {
      return;
   }
   const auto triangles = welded->triangulate();
   CHECK(triangles.isWatertight());
   const double expected = plate.triangulate().volume() + stick.triangulate().volume() * 4.0 / 6.0;
   CHECK(std::abs(triangles.volume() - expected) < 0.03 * expected);
   float worst = 0.f;
   for (const auto& p : welded->positions)
   {
      worst = std::max(worst, std::abs(std::min(slab(p), peg(p))));
   }
   CHECK(worst < 0.1f);
   const auto quads = std::ranges::count_if(welded->faces, [](const PolygonFace& face) { return face.quad(); });
   std::printf(
      "    ringless peg: %zu faces, %lld quads, volume %.2f of %.2f, worst corner %.3f mm\n",
      welded->faces.size(),
      static_cast<long long>(quads),
      triangles.volume(),
      expected,
      worst
   );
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

namespace
{
/// \brief the distance of the box from `low` to `high`.
float box(glm::vec3 p, glm::vec3 low, glm::vec3 high)
{
   const auto q = glm::abs(p - 0.5f * (low + high)) - 0.5f * (high - low);
   return glm::length(glm::max(q, 0.f)) + std::min(std::max({q.x, q.y, q.z}), 0.f);
}

/// \brief the box from `low` to `high` as an even grid of `cells` quads along each side.
PolygonMesh boxMesh(glm::vec3 low, glm::vec3 high, glm::ivec3 cells)
{
   PolygonMesh mesh;
   std::map<std::tuple<int, int, int>, uint32_t> corners;
   const auto corner = [&](glm::ivec3 c)
   {
      const auto [it, added] = corners.try_emplace({c.x, c.y, c.z}, static_cast<uint32_t>(mesh.positions.size()));
      if (added)
      {
         mesh.positions.push_back(low + (high - low) * glm::vec3(c) / glm::vec3(cells));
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
                  std::swap(face.corners[1], face.corners[3]);
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }
   return mesh;
}

/// \brief the box from `low` to `high` (whole millimetres) as an even grid of 1 mm quads.
PolygonMesh boxMesh(glm::vec3 low, glm::vec3 high)
{
   return boxMesh(low, high, glm::ivec3(glm::round(high - low)));
}

/// \brief the sharpest fold inside any quad, in degrees: the angle between the halves either diagonal cuts it into.
/// A quad bent over a sharp edge of the solid folds by about the edge's angle.
float worstFold(const PolygonMesh& mesh)
{
   float worst = 0.f;
   for (const auto& face : mesh.faces)
   {
      if (!face.quad())
      {
         continue;
      }
      const auto& c = face.corners;
      const auto& p = mesh.positions;
      for (int k = 0; k < 2; ++k)
      {
         const auto n1 = glm::cross(p[c[k + 1]] - p[c[k]], p[c[k + 2]] - p[c[k]]);
         const auto n2 = glm::cross(p[c[(k + 2) % 4]] - p[c[k]], p[c[(k + 3) % 4]] - p[c[k]]);
         const float lengths = glm::length(n1) * glm::length(n2);
         if (lengths > 0.f)
         {
            worst = std::max(worst, glm::degrees(std::acos(std::clamp(glm::dot(n1, n2) / lengths, -1.f, 1.f))));
         }
      }
   }
   return worst;
}

/// \brief welds two flush boxes and checks the result is their union: closed, the expected volume, every corner on
/// the union's surface, quads only and none folded over an edge.
void checkFlushUnion(
   glm::vec3 a_low,
   glm::vec3 a_high,
   const PolygonMesh& a_mesh,
   glm::vec3 b_low,
   glm::vec3 b_high,
   const PolygonMesh& b_mesh,
   double expected
)
{
   const auto a_distance = [=](glm::vec3 p) { return box(p, a_low, a_high); };
   const auto b_distance = [=](glm::vec3 p) { return box(p, b_low, b_high); };
   const auto a_grid = sampled(a_distance, a_low - 2.f, a_high + 2.f, 0.25f);
   const auto b_grid = sampled(b_distance, b_low - 2.f, b_high + 2.f, 0.25f);
   const WeldPiece a{1, a_mesh, SolidField::of(a_grid)}, b{2, b_mesh, SolidField::of(b_grid)};
   const auto welded = weldOverlap(a, b);
   CHECK(welded.has_value());
   if (!welded)
   {
      return;
   }
   const auto triangles = welded->triangulate();
   CHECK(triangles.isWatertight());
   CHECK(std::abs(triangles.volume() - expected) < 0.01 * expected);
   float worst = 0.f;
   for (const auto& p : welded->positions)
   {
      worst = std::max(worst, std::abs(std::min(a_distance(p), b_distance(p))));
   }
   CHECK(worst < 0.05f);
   const float fold = worstFold(*welded);
   std::printf(
      "    flush union: %zu faces, %zu triangles, volume %.2f of %.2f, worst corner %.3f mm, worst fold %.0f deg\n",
      welded->faces.size(),
      triangleCount(*welded),
      triangles.volume(),
      expected,
      worst,
      fold
   );
   CHECK(triangleCount(*welded) == 0);
   CHECK(fold < 30.f);
}
}  // namespace

TEST_CASE(weldingACrossOfTwoFlushBarsKeepsOneFlatTop)
{
   // A D-pad: a bar along x and one along y, both 2 mm high, so their tops and bottoms lie in one plane and no
   // crease runs across them. The weld keeps one copy of the shared top and bottom and joins the bars along the
   // four upright edges where their sides meet: closed, the cross's volume, nothing off its surface.
   const glm::vec3 a_low(-6, -2, 0), a_high(6, 2, 2), b_low(-2, -6, 0), b_high(2, 6, 2);
   checkFlushUnion(a_low, a_high, boxMesh(a_low, a_high), b_low, b_high, boxMesh(b_low, b_high), 160.0);
}

TEST_CASE(weldingFlushBarsWhoseQuadsDoNotLineUpEndsTheCreasesOnCorners)
{
   // A T: a bar along y in quads of about 0.8 mm ends inside a bar along x in 1 mm quads, both 2 mm high. The
   // upright creases where the bars' sides meet end on the flush top and bottom between the corners of either bar;
   // the weld gives the openings corners there, and evens out their corner counts along the flush stretches.
   const glm::vec3 a_low(-6, -2, 0), a_high(6, 2, 2), b_low(-1.25f, -7.f, 0.f), b_high(1.25f, 0.4f, 2.f);
   checkFlushUnion(
      a_low, a_high, boxMesh(a_low, a_high), b_low, b_high, boxMesh(b_low, b_high, glm::ivec3(3, 9, 3)), 96.0 + 2.5 * 5.0 * 2.0
   );
}

namespace
{
/// \brief a screen lens: a 20 x 16 mm plate 0.35 mm thick in 2 mm quads, with a 14 x 10 mm window cut from above
/// down to 0.025 mm over its bottom, as the Game Boy's lens and display window. `exact` gives both their formulas
/// as distances, else grids sampled every 0.1 mm, finer than the GPU's but still coarse across the thin plate.
std::optional<PolygonMesh> thinFloorCut(bool exact, double& expected)
{
   static const glm::vec3 lens_low(-10, -8, 0), lens_high(10, 8, 0.35f), window_low(-7, -5, 0.025f), window_high(7, 5, 0.525f);
   const auto lens = [](glm::vec3 p) { return box(p, lens_low, lens_high); };
   const auto window = [](glm::vec3 p) { return box(p, window_low, window_high); };
   static const auto lens_grid = sampled(lens, lens_low - 1.f, lens_high + 1.f, 0.1f);
   static const auto window_grid = sampled(window, window_low - 1.f, window_high + 1.f, 0.1f);
   const WeldPiece a{1, boxMesh(lens_low, lens_high, glm::ivec3(10, 8, 1)), exact ? SolidField::of(lens) : SolidField::of(lens_grid)};
   const WeldPiece b{
      2, boxMesh(window_low, window_high, glm::ivec3(7, 5, 1)), exact ? SolidField::of(window) : SolidField::of(window_grid)
   };
   expected = 20.0 * 16.0 * 0.35 - 14.0 * 10.0 * 0.325;
   return weldOverlap(a, complement(b), Join::Intersect);
}
}  // namespace

TEST_CASE(cuttingAWindowThatLeavesAThinFloorKeepsTheFloor)
{
   // With the exact distances the cut leaves the 0.025 mm floor under the window: closed, the right volume.
   double expected = 0.0;
   const auto cut = thinFloorCut(true, expected);
   CHECK(cut.has_value());
   if (!cut)
   {
      return;
   }
   const auto triangles = cut->triangulate();
   CHECK(triangles.isWatertight());
   std::printf(
      "    thin floor: %zu faces, %zu triangles, volume %.3f of %.3f\n",
      cut->faces.size(),
      triangleCount(*cut),
      triangles.volume(),
      expected
   );
   CHECK(std::abs(triangles.volume() - expected) < 0.01 * expected);
   CHECK(triangleCount(*cut) == 0);
   const auto floor_corners = std::ranges::count_if(cut->positions, [](glm::vec3 p) { return std::abs(p.z - 0.025f) < 1e-3f; });
   CHECK(floor_corners >= 4);
}

namespace
{
/// \brief the volume enclosed where `distance` is below zero, counted on cells of `step` inside the box.
double volumeInside(const std::function<float(glm::vec3)>& distance, glm::vec3 low, glm::vec3 high, float step)
{
   double volume = 0.0;
   for (float z = low.z + 0.5f * step; z < high.z; z += step)
   {
      for (float y = low.y + 0.5f * step; y < high.y; y += step)
      {
         for (float x = low.x + 0.5f * step; x < high.x; x += step)
         {
            volume += (distance(glm::vec3(x, y, z)) < 0.f) ? 1.0 : 0.0;
         }
      }
   }
   return volume * step * step * step;
}

struct BlendCase
{
   Join join;
   Blend blend;
   float radius;
   std::function<float(glm::vec3)> exact;  //!< the blended solid written out as in the GLSL
};

/// \brief joins the plate and the peg with a blend and checks the result against the blended solid itself:
/// closed, mostly quads, every new corner on the blended surface and the same volume.
void checkBlendedJoin(const BlendCase& c)
{
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -2), glm::vec3(14, 14, 6), 0.25f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, 0), glm::vec3(5, 5, 10), 0.125f);
   const auto plate = plateMesh();
   const WeldPiece a{1, plate, SolidField::of(slab_grid)}, b0{2, pegMesh(), SolidField::of(peg_grid)};
   const auto b = (c.join == Join::Unite) ? b0 : complement(b0);
   const auto joined = blendOverlap(a, b, c.join, c.blend, c.radius);
   CHECK(joined.has_value());
   if (!joined)
   {
      return;
   }
   const auto triangles = joined->triangulate();
   CHECK(triangles.isWatertight());
   const auto quads = std::ranges::count_if(joined->faces, [](const PolygonFace& face) { return face.quad(); });
   CHECK(quads * 10 >= static_cast<long long>(joined->faces.size()) * 9);

   // The corners the join made or moved are the ones neither piece had. Each lies on the true blended surface,
   // within a fiftieth of a quad, although the sampled grids are an eighth to a quarter of a quad apart.
   const auto field = joinedField(a.field, b.field, c.join, c.blend, c.radius);
   size_t band_corners = 0;
   float worst = 0.f;
   for (const auto& p : joined->positions)
   {
      const bool from_a = std::ranges::find(plate.positions, p) != plate.positions.end();
      const bool from_b = std::ranges::find(b.mesh.positions, p) != b.mesh.positions.end();
      if (!from_a && !from_b)
      {
         ++band_corners;
         worst = std::max(worst, std::abs(c.exact(p)));
         CHECK(field.at(p).has_value());
      }
   }
   CHECK(band_corners >= 32);  // at least two rings of new corners around the peg
   CHECK(worst < 0.02f);

   std::printf(
      "    blended: %zu faces, %zu triangles, worst corner %.3f mm, worst fold %.0f deg\n",
      joined->faces.size(),
      triangleCount(*joined),
      worst,
      worstFold(*joined)
   );
   const double expected = volumeInside(c.exact, glm::vec3(-13, -13, -1), glm::vec3(13, 13, 9), 0.1f);
   CHECK(std::abs(triangles.volume() - expected) < 0.01 * expected);
}

float smoothMin(float a, float b, float k)
{
   const float h = std::max(k - std::abs(a - b), 0.f) / k;
   return std::min(a, b) - h * h * k * 0.25f;
}
}  // namespace

TEST_CASE(aSmoothUnionGivesThePegARoundedFootOfQuads)
{
   constexpr float r = 1.5f;
   checkBlendedJoin({Join::Unite, Blend::Smooth, r, [](glm::vec3 p) { return smoothMin(slab(p), peg(p), r); }});
}

TEST_CASE(aSmoothSubtractGivesThePocketARoundedRim)
{
   constexpr float r = 1.f;
   checkBlendedJoin({Join::Intersect, Blend::Smooth, r, [](glm::vec3 p) { return -smoothMin(-slab(p), peg(p), r); }});
}

TEST_CASE(aChamferUnionGivesThePegAFlatBevelledFoot)
{
   constexpr float r = 1.5f;
   checkBlendedJoin(
      {Join::Unite,
       Blend::Chamfer,
       r,
       [](glm::vec3 p)
       {
          const float a = slab(p), b = peg(p);
          return std::min(std::min(a, b), (a + b - r) * 0.70710678f);
       }}
   );
}

TEST_CASE(solidFieldBlendsMatchTheOperationFormulas)
{
   // Two half spaces crossing at a right angle along the z axis: x < 0 and y < 0. Sampled exactly by the grid.
   const auto x_grid = sampled([](glm::vec3 p) { return p.x; }, glm::vec3(-3), glm::vec3(3), 0.25f);
   const auto y_grid = sampled([](glm::vec3 p) { return p.y; }, glm::vec3(-3), glm::vec3(3), 0.25f);
   const auto x = SolidField::of(x_grid), y = SolidField::of(y_grid);
   constexpr float r = 1.f;
   const glm::vec3 p(0.3f, 0.2f, 0.1f);
   const float a = p.x, b = p.y, c = 0.70710678f;
   const auto value = [&](const SolidField& f) { return f.at(p)->value; };
   CHECK(std::abs(value(x.united(y, Blend::Smooth, r)) - smoothMin(a, b, r)) < 1e-4f);
   CHECK(std::abs(value(x.intersected(y, Blend::Smooth, r)) + smoothMin(-a, -b, r)) < 1e-4f);
   CHECK(std::abs(value(x.without(y, Blend::Smooth, r)) + smoothMin(-a, b, r)) < 1e-4f);
   CHECK(std::abs(value(x.united(y, Blend::Chamfer, r)) - std::min(std::min(a, b), (a + b - r) * c)) < 1e-4f);
   CHECK(std::abs(value(x.intersected(y, Blend::Chamfer, r)) - std::max(std::max(a, b), (a + b + r) * c)) < 1e-4f);
   CHECK(std::abs(value(x.without(y, Blend::Chamfer, r)) - std::max(std::max(a, -b), (a - b + r) * c)) < 1e-4f);
   // The direction is the slope of the formula: a small step along each axis changes the distance accordingly.
   const auto smooth = x.united(y, Blend::Smooth, r);
   const auto g = smooth.at(p)->gradient;
   constexpr float e = 1e-3f;
   const float dx = (smoothMin(a + e, b, r) - smoothMin(a - e, b, r)) / (2.f * e);
   const float dy = (smoothMin(a, b + e, r) - smoothMin(a, b - e, r)) / (2.f * e);
   CHECK(std::abs(g.x - dx) < 1e-2f);
   CHECK(std::abs(g.y - dy) < 1e-2f);
}

TEST_CASE(anExactSolidFieldGivesTheDistanceAndItsDirectionEverywhere)
{
   // A sphere of radius 2 given by its formula: exact far beyond any grid, with the unit normal as direction.
   const auto sphere = SolidField::of([](glm::vec3 p) { return glm::length(p) - 2.f; });
   CHECK(std::abs(sphere.at(glm::vec3(30.f, -40.f, 0.f))->value - 48.f) < 1e-4f);
   const glm::vec3 near_point(1.2f, -1.6f, 0.4f);
   const auto sample = sphere.at(near_point);
   CHECK(sample.has_value());
   CHECK(std::abs(sample->value - (glm::length(near_point) - 2.f)) < 1e-6f);
   CHECK(glm::length(sample->gradient - glm::normalize(near_point)) < 1e-3f);
   CHECK(sphere.grids().empty());
   // It joins sampled parts like any other: united with a half space x > 1 the far side of the sphere is unchanged.
   const auto plane = sampled([](glm::vec3 p) { return 1.f - p.x; }, glm::vec3(-3), glm::vec3(3), 0.25f);
   const auto joined = sphere.united(SolidField::of(plane));
   CHECK(std::abs(joined.at(glm::vec3(-2.5f, 0.f, 0.f))->value - 0.5f) < 1e-4f);
   CHECK(joined.grids().size() == 1);
   CHECK(SolidField::of(std::function<float(glm::vec3)>{}).empty());
}

namespace
{
/// \brief a round bar along x, `segments` corners round with a corner at its bottom (turned on by `turn` of a
/// segment) and `rings` rings along,
/// its ends closed by fans, as the quad remesher covers a hinge barrel.
PolygonMesh barrelMesh(float radius, float length, int segments, int rings, float turn = 0.f)
{
   PolygonMesh mesh;
   const auto at = [&](int ring, int i) { return static_cast<uint32_t>(ring * segments + (i % segments)); };
   for (int ring = 0; ring <= rings; ++ring)
   {
      for (int i = 0; i < segments; ++i)
      {
         const float angle = -1.5707963f + 6.2831853f * (static_cast<float>(i) + turn) / segments;
         mesh.positions.emplace_back(-0.5f * length + length * ring / rings, radius * std::cos(angle), radius * std::sin(angle));
      }
   }
   for (int ring = 0; ring < rings; ++ring)
   {
      for (int i = 0; i < segments; ++i)
      {
         mesh.faces.push_back({{at(ring, i), at(ring, i + 1), at(ring + 1, i + 1), at(ring + 1, i)}});
      }
   }
   for (const int ring : {0, rings})
   {
      const auto centre = static_cast<uint32_t>(mesh.positions.size());
      mesh.positions.emplace_back(-0.5f * length + length * ring / rings, 0.f, 0.f);
      for (int i = 0; i < segments; ++i)
      {
         mesh.faces.push_back(
            ring ? PolygonFace{{at(ring, i), at(ring, i + 1), centre, centre}} : PolygonFace{{at(ring, i + 1), at(ring, i), centre, centre}}
         );
      }
   }
   return mesh;
}

/// \brief the Game Boy's hinge barrel (radius 5.13 mm, quads about 3.5 mm) with an accessory slot 0.95 mm wide and
/// 5.8 mm long cut 0.68 mm deep into its underside along its axis: the slot is narrower than the barrel's quads.
/// Checks the cut closes, reaches the slot's floor, leaves no face across the slot and no new triangle.
void checkSlotInBarrel(Blend blend, float radius, float turn)
{
   const float r = 5.13f;
   const glm::vec3 slot_low(-2.9f, -0.475f, -5.95f), slot_high(2.9f, 0.475f, -4.45f);
   const auto barrel = [=](glm::vec3 p)
   {
      const glm::vec2 d(glm::length(glm::vec2(p.y, p.z)) - r, std::abs(p.x) - 10.f);
      return std::min(std::max(d.x, d.y), 0.f) + glm::length(glm::max(d, 0.f));
   };
   const auto slot = [=](glm::vec3 p) { return box(p, slot_low, slot_high); };
   const auto bar = barrelMesh(r, 20.f, 9, 6, turn);
   const WeldPiece a{1, bar, SolidField::of(barrel)};
   const WeldPiece b{2, boxMesh(slot_low, slot_high, glm::ivec3(6, 1, 2)), SolidField::of(slot)};
   const auto cut = blendOverlap(a, complement(b), Join::Intersect, blend, radius);
   CHECK(cut.has_value());
   if (!cut)
   {
      return;
   }
   const auto triangles = cut->triangulate();
   CHECK(triangles.isWatertight());
   // Every corner on the cut surface, the slot's floor among them, and no face spanning across the slot.
   const auto cut_surface = [&](glm::vec3 p) { return std::max(barrel(p), -slot(p)); };
   float worst = 0.f;
   for (const auto& p : cut->positions)
   {
      worst = std::max(worst, std::abs(cut_surface(p)));
   }
   const auto floor_corners =
      std::ranges::count_if(cut->positions, [&](glm::vec3 p) { return (std::abs(p.y) < 0.5f) && (std::abs(p.z - slot_high.z) < 0.05f); });
   const auto across = std::ranges::count_if(
      cut->faces,
      [&](const PolygonFace& face)
      {
         glm::vec3 centre(0.f);
         for (int k = 0; k < face.cornerCount(); ++k)
         {
            centre += cut->positions[face.corners[k]] / static_cast<float>(face.cornerCount());
         }
         // deeper inside the slot than a quarter of its width: the face lies across it
         const bool bad = (slot(centre) < -0.25f * (slot_high.y - slot_low.y)) && (barrel(centre) < 0.f);
         return bad;
      }
   );
   std::printf(
      "    slot: %zu faces, %zu triangles, worst corner %.3f mm, %lld floor corners, %lld faces across the slot\n",
      cut->faces.size(),
      triangleCount(*cut),
      worst,
      static_cast<long long>(floor_corners),
      static_cast<long long>(across)
   );
   CHECK(worst < 0.05f + radius);
   CHECK(across == 0);
   // Only the barrel's own end caps are triangles: faces near the slot are cut finer, the caps far off stay.
   CHECK(triangleCount(*cut) <= 18);
   CHECK(floor_corners >= 2);
}
}  // namespace

TEST_CASE(cuttingASlotNarrowerThanTheQuadsIntoABarrelCloses)
{
   checkSlotInBarrel(Blend::Sharp, 0.f, 0.f);
   checkSlotInBarrel(Blend::Sharp, 0.f, 0.5f);  // no corner of the barrel inside the slot
}

TEST_CASE(cuttingASmoothSlotNarrowerThanTheQuadsIntoABarrelCloses)
{
   checkSlotInBarrel(Blend::Smooth, 0.22f, 0.f);
   checkSlotInBarrel(Blend::Smooth, 0.22f, 0.5f);
}

namespace
{
/// \brief the box from `low` to `high` with all its edges rounded by `rounding`.
float roundedBox(glm::vec3 p, glm::vec3 low, glm::vec3 high, float rounding)
{
   const auto q = glm::abs(p - 0.5f * (low + high)) - 0.5f * (high - low) + rounding;
   return glm::length(glm::max(q, 0.f)) + std::min(std::max({q.x, q.y, q.z}), 0.f) - rounding;
}

/// \brief the mesh with each corner moved onto the surface of `field`.
PolygonMesh onto(PolygonMesh mesh, const SolidField& field)
{
   for (auto& p : mesh.positions)
   {
      for (int step = 0; step < 8; ++step)
      {
         const auto s = field.at(p);
         p -= s->gradient * (s->value / std::max(glm::dot(s->gradient, s->gradient), 1e-6f));
      }
   }
   return mesh;
}
}  // namespace

namespace
{
/// \brief the Game Boy's battery cover: a plate 0.6 mm thick with rounded edges under the shell's flat bottom (its
/// own edges rounded by 1.9 mm), only 0.03 mm inside it, smoothly united with a 0.45 mm radius, both covered in
/// quads of about 3.6 mm. The fillet is wider than the overlap, so the rows bend round the cover's thin rounded
/// edge. `cell` samples both on grids that coarse (0: their exact distances).
void checkThinCover(float cell)
{
   constexpr float r = 0.45f;
   const glm::vec3 shell_low(-21.6f, -21.6f, 0.f), shell_high(21.6f, 21.6f, 10.8f), cover_low(-14.4f, -7.2f, -0.57f),
      cover_high(14.4f, 7.2f, 0.03f);
   const auto shell = [=](glm::vec3 p) { return roundedBox(p, shell_low, shell_high, 1.9f); };
   const auto cover = [=](glm::vec3 p) { return roundedBox(p, cover_low, cover_high, 0.3f); };
   const auto shell_grid = (cell > 0.f) ? sampled(shell, shell_low - 1.f, shell_high + 1.f, cell) : DistanceGrid{};
   const auto cover_grid = (cell > 0.f) ? sampled(cover, cover_low - 1.f, cover_high + 1.f, cell) : DistanceGrid{};
   const auto shell_mesh = onto(boxMesh(shell_low, shell_high, glm::ivec3(12, 12, 3)), SolidField::of(shell));
   const WeldPiece a{1, shell_mesh, (cell > 0.f) ? SolidField::of(shell_grid) : SolidField::of(shell)};
   const WeldPiece b{
      2,
      onto(boxMesh(cover_low, cover_high, glm::ivec3(8, 4, 1)), SolidField::of(cover)),
      (cell > 0.f) ? SolidField::of(cover_grid) : SolidField::of(cover)
   };
   const auto joined = blendOverlap(a, b, Join::Unite, Blend::Smooth, r);
   CHECK(joined.has_value());
   if (!joined)
   {
      return;
   }
   const auto triangles = joined->triangulate();
   CHECK(triangles.isWatertight());
   const auto exact = [&](glm::vec3 p) { return smoothMin(shell(p), cover(p), r); };
   float worst = 0.f;
   for (const auto& p : joined->positions)
   {
      worst = std::max(worst, std::abs(exact(p)));
   }
   // What the cover and its foot add to the shell, measured on the exact solids so the shell's coarse rounded
   // edges cancel out.
   const glm::vec3 low(-16, -9, -1), high(16, 9, 1);
   const double added = triangles.volume() - shell_mesh.triangulate().volume();
   const double expected = volumeInside(exact, low, high, 0.05f) - volumeInside(shell, low, high, 0.05f);
   std::printf(
      "    cover: %zu faces, %zu triangles, worst corner %.3f mm, adds %.1f of %.1f mm3\n",
      joined->faces.size(),
      triangleCount(*joined),
      worst,
      added,
      expected
   );
   CHECK(worst < 0.05f);
   CHECK(std::abs(added - expected) < 0.05 * expected);
}
}  // namespace

TEST_CASE(aThinCoverBarelyInsideAShellJoinsWithASmoothFoot)
{
   checkThinCover(0.f);
   checkThinCover(0.3f);  // coarse grids: the middle of a face bent round the thin cover lies where they blur
}

namespace
{
/// \brief smoothly unites two pieces given by their distances and quad meshes and checks the result against the
/// blended solid itself: closed, every corner on its surface, its volume, no quad folded over, and how many triangles.
/// `cell` samples both distances on grids that coarse (0: their exact distances).
void checkSmoothUnion(
   const char* what,
   const std::function<float(glm::vec3)>& a_distance,
   const PolygonMesh& a_mesh,
   const std::function<float(glm::vec3)>& b_distance,
   const PolygonMesh& b_mesh,
   float r,
   glm::vec3 low,
   glm::vec3 high,
   float volume_step,
   size_t most_triangles,
   float cell = 0.f
)
{
   const auto a_grid = (cell > 0.f) ? sampled(a_distance, low, high, cell) : DistanceGrid{};
   const auto b_grid = (cell > 0.f) ? sampled(b_distance, low, high, cell) : DistanceGrid{};
   const WeldPiece a{1, a_mesh, (cell > 0.f) ? SolidField::of(a_grid) : SolidField::of(a_distance)};
   const WeldPiece b{2, b_mesh, (cell > 0.f) ? SolidField::of(b_grid) : SolidField::of(b_distance)};
   const auto joined = blendOverlap(a, b, Join::Unite, Blend::Smooth, r);
   CHECK(joined.has_value());
   if (!joined)
   {
      return;
   }
   const auto triangles = joined->triangulate();
   CHECK(triangles.isWatertight());
   const auto exact = [&](glm::vec3 p) { return smoothMin(a_distance(p), b_distance(p), r); };
   float worst = 0.f;
   for (const auto& p : joined->positions)
   {
      worst = std::max(worst, std::abs(exact(p)));
   }
   const double expected = volumeInside(exact, low, high, volume_step);
   const float fold = worstFold(*joined);
   std::printf(
      "    %s: %zu faces, %zu triangles, worst corner %.3f mm, volume %.1f of %.1f, worst fold %.0f deg\n",
      what,
      joined->faces.size(),
      triangleCount(*joined),
      worst,
      triangles.volume(),
      expected,
      fold
   );
   CHECK(worst < 0.05f);
   CHECK(std::abs(triangles.volume() - expected) < 0.01 * expected);
   CHECK(fold < 45.f);
   CHECK(triangleCount(*joined) <= most_triangles);
}
}  // namespace

TEST_CASE(aSmoothCrossOfTwoFlushBarsBulgesWhereTheTopsMeet)
{
   // The Game Boy's D-pad: two flush bars smoothly united with a 1 mm radius. Where both tops lie on one plane the
   // smooth minimum lifts the shared top about a quarter of a millimetre, and the upright creases become fillets.
   const glm::vec3 a_low(-6, -2, 0), a_high(6, 2, 2), b_low(-2, -6, 0), b_high(2, 6, 2);
   checkSmoothUnion(
      "smooth cross",
      [=](glm::vec3 p) { return box(p, a_low, a_high); },
      boxMesh(a_low, a_high),
      [=](glm::vec3 p) { return box(p, b_low, b_high); },
      boxMesh(b_low, b_high),
      1.f,
      glm::vec3(-7, -7, -1),
      glm::vec3(7, 7, 3),
      0.05f,
      0
   );
   // On grids sampled every quarter quad, as the exports' sampled parts.
   checkSmoothUnion(
      "smooth cross on grids",
      [=](glm::vec3 p) { return box(p, a_low, a_high); },
      boxMesh(a_low, a_high),
      [=](glm::vec3 p) { return box(p, b_low, b_high); },
      boxMesh(b_low, b_high),
      1.f,
      glm::vec3(-7, -7, -1),
      glm::vec3(7, 7, 3),
      0.05f,
      0,
      0.25f
   );
}

TEST_CASE(aWideSmoothUnionJoinsTwoBigRoundedParts)
{
   // The toy plane's hull: a long rounded body with a rounded block on its back as wide as the body, smoothly
   // united with a 6 mm radius, both covered in quads of about 4 mm.
   const glm::vec3 a_low(-20, -60, -12), a_high(20, 60, 12), b_low(-19.5f, -24, 2), b_high(19.5f, 24, 20);
   const auto hull = [=](glm::vec3 p) { return roundedBox(p, a_low, a_high, 10.f); };
   const auto shoulders = [=](glm::vec3 p) { return roundedBox(p, b_low, b_high, 5.f); };
   checkSmoothUnion(
      "wide smooth union",
      hull,
      onto(boxMesh(a_low, a_high, glm::ivec3(10, 30, 6)), SolidField::of(hull)),
      shoulders,
      onto(boxMesh(b_low, b_high, glm::ivec3(10, 12, 5)), SolidField::of(shoulders)),
      6.f,
      glm::vec3(-27, -67, -19),
      glm::vec3(27, 67, 27),
      0.25f,
      0
   );
   // A narrower block, its sides well inside the body's: the fillet runs round it on the body's back.
   const glm::vec3 c_low(-12, -24, 2), c_high(12, 24, 20);
   const auto block = [=](glm::vec3 p) { return roundedBox(p, c_low, c_high, 5.f); };
   checkSmoothUnion(
      "narrower block",
      hull,
      onto(boxMesh(a_low, a_high, glm::ivec3(10, 30, 6)), SolidField::of(hull)),
      block,
      onto(boxMesh(c_low, c_high, glm::ivec3(6, 12, 5)), SolidField::of(block)),
      6.f,
      glm::vec3(-27, -67, -19),
      glm::vec3(27, 67, 27),
      0.25f,
      0
   );
}

namespace
{
/// \brief a round bar standing along z from `bottom` to `top`, `segments` corners round with only its two rims, its
/// ends closed by fans, as an exact cylinder comes.
PolygonMesh cylinderMesh(glm::vec2 centre, float radius, float bottom, float top, int segments)
{
   PolygonMesh mesh;
   for (const float z : {bottom, top})
   {
      for (int i = 0; i < segments; ++i)
      {
         const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
         mesh.positions.emplace_back(centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle), z);
      }
   }
   const auto at = [&](int rim, int i) { return static_cast<uint32_t>(rim * segments + (i % segments)); };
   for (int i = 0; i < segments; ++i)
   {
      mesh.faces.push_back({{at(0, i), at(0, i + 1), at(1, i + 1), at(1, i)}});
   }
   for (const int rim : {0, 1})
   {
      const auto middle = static_cast<uint32_t>(mesh.positions.size());
      mesh.positions.emplace_back(centre.x, centre.y, rim ? top : bottom);
      for (int i = 0; i < segments; ++i)
      {
         mesh.faces.push_back(
            rim ? PolygonFace{{at(1, i), at(1, i + 1), middle, middle}} : PolygonFace{{at(0, i + 1), at(0, i), middle, middle}}
         );
      }
   }
   return mesh;
}
}  // namespace

namespace
{
float medianEdge(const PolygonMesh& mesh)
{
   std::vector<float> lengths;
   for (const auto& face : mesh.faces)
   {
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         lengths.push_back(glm::distance(mesh.positions[face.corners[k]], mesh.positions[face.corners[(k + 1) % face.cornerCount()]]));
      }
   }
   std::ranges::nth_element(lengths, lengths.begin() + lengths.size() / 2);
   return lengths[lengths.size() / 2];
}

/// \brief what the recipe does when a join does not close: the edges of every face near the part cut to about the
/// part's edge length (copied from the recipe's own retry, src/gpu/recipetopology.cpp).
PolygonMesh recipeFinerNear(const PolygonMesh& mesh, const PolygonMesh& other)
{
   const float spacing = medianEdge(other);
   glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
   for (const auto& p : other.positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   low -= spacing;
   high += spacing;
   const auto& positions = mesh.positions;
   std::set<std::pair<uint32_t, uint32_t>> near_edges;
   for (const auto& face : mesh.faces)
   {
      glm::vec3 face_low(std::numeric_limits<float>::max()), face_high(-std::numeric_limits<float>::max());
      const int count = face.cornerCount();
      for (int k = 0; k < count; ++k)
      {
         face_low = glm::min(face_low, positions[face.corners[k]]);
         face_high = glm::max(face_high, positions[face.corners[k]]);
      }
      if (glm::all(glm::lessThanEqual(face_low, high)) && glm::all(glm::greaterThanEqual(face_high, low)))
      {
         for (int k = 0; k < count; ++k)
         {
            const uint32_t u = face.corners[k], v = face.corners[(k + 1) % count];
            near_edges.emplace(std::min(u, v), std::max(u, v));
         }
      }
   }
   return refineEdges(
      mesh,
      [&](uint32_t u, uint32_t v)
      {
         const bool near = near_edges.contains({std::min(u, v), std::max(u, v)});
         const float length = glm::distance(positions[u], positions[v]);
         return (!near || (length < 1.5f * spacing)) ? 1 : static_cast<int>(std::ceil(length / spacing));
      }
   );
}

/// \brief the field of a sampled part that adds one to `lookups` for every distance read from the grid.
SolidField countedField(const DistanceGrid& grid, size_t& lookups)
{
   const auto field = SolidField::of(grid);
   return SolidField::of(
      [field, &lookups](glm::vec3 p)
      {
         ++lookups;
         return field.at(p)->value;
      },
      &grid
   );
}

// The limits on the work of a weld: how often it may ask for a part's distance. Unlike a time limit they do not depend
// on how busy the machine is. Exact parts need at most about 590'000 lookups below, so theirs leaves five times that.
// Sampled parts need at most about 12.4 million, and 38 million when a weld may try any number of ring cuts, so theirs
// leaves twice the need and still notices that.
constexpr size_t most_exact_lookups = 3'000'000;
constexpr size_t most_sampled_lookups = 25'000'000;

/// \brief a plate with the holes of a speaker cut into it, and how many of the sixteen closed.
struct Speaker
{
   PolygonMesh mesh;
   int closed = 0;
};

/// \brief cuts the Game Boy's speaker: sixteen round holes 1 mm across, 4 by 4 about 4 mm apart, one after the other
/// 2.5 mm deep into the flat top of a shell covered in quads of 3.6 mm, on sampled grids. Before each cut the list of
/// the shell's faces is turned to start at `first_face`.
Speaker cutSpeaker(size_t first_face)
{
   const glm::vec3 low(-20.f, -20.f, 0.f), high(20.f, 20.f, 8.f);
   const auto plate = [=](glm::vec3 p) { return box(p, low, high); };
   const auto plate_grid = sampled(plate, low - 1.f, high + 1.f, 0.2f);
   WeldPiece built{1, boxMesh(low, high, glm::ivec3(11, 11, 2)), SolidField::of(plate_grid)};
   std::vector<DistanceGrid> grids;
   grids.reserve(16);
   int closed = 0;
   for (int k = 0; k < 16; ++k)
   {
      auto& faces = built.mesh.faces;
      std::ranges::rotate(faces, faces.begin() + static_cast<std::ptrdiff_t>(first_face % faces.size()));
      const glm::vec2 centre(-5.85f + 3.9f * static_cast<float>(k % 4), -6.1f + 4.07f * static_cast<float>(k / 4));
      const auto hole = [=](glm::vec3 p)
      {
         const glm::vec2 d(glm::length(glm::vec2(p) - centre) - 0.5f, std::abs(p.z - 7.f) - 1.5f);
         return std::min(std::max(d.x, d.y), 0.f) + glm::length(glm::max(d, 0.f));
      };
      grids.push_back(sampled(hole, glm::vec3(centre - 1.5f, 4.5f), glm::vec3(centre + 1.5f, 9.5f), 0.05f));
      const WeldPiece part{2, cylinderMesh(centre, 0.5f, 5.5f, 8.5f, 8), SolidField::of(grids.back())};
      auto cut = weldOverlap(built, complement(part), Join::Intersect);
      if (!cut)
      {
         const WeldPiece finer{1, recipeFinerNear(built.mesh, part.mesh), built.field};
         const WeldPiece rows{2, refineToEdgeLength(part.mesh, 4.8f), part.field};
         cut = weldOverlap(finer, complement(rows), Join::Intersect);
      }
      if (cut)
      {
         ++closed;
         built.mesh = *cut;
         built.field = joinedField(built.field, part.field.complement(), Join::Intersect);
      }
   }
   return {std::move(built.mesh), closed};
}
}  // namespace

TEST_CASE(cuttingSixteenSmallHolesIntoABigFlatFaceStaysQuick)
{
   // Every hole closes, and the faces stay few: the cuts were slow when the faces had grown to 14'000.
   const auto speaker = cutSpeaker(0);
   const auto triangles = speaker.mesh.triangulate();
   std::printf(
      "    speaker: %d of 16 holes closed, %zu faces, %zu triangles\n",
      speaker.closed,
      speaker.mesh.faces.size(),
      triangleCount(speaker.mesh)
   );
   CHECK(speaker.closed == 16);
   CHECK(speaker.mesh.faces.size() < 8000);
   CHECK(triangles.isWatertight());
}

TEST_CASE(cuttingHolesDoesNotDependOnTheOrderOfTheFaces)
{
   // A join once started at whichever corner came first, and some orders left a hole open.
   for (const size_t first_face : {7, 50, 101, 333})
   {
      const auto speaker = cutSpeaker(first_face);
      CHECK(speaker.closed == 16);
      CHECK(speaker.mesh.faces.size() < 8000);
   }
}

TEST_CASE(weldingTheBatteryCoverSharpNeverCrashes)
{
   // The Game Boy's battery cover as the recipe joins it, its 0.45 mm blend made sharp: a plate 0.6 mm thick with
   // edges rounded 0.35 mm, 0.33 mm inside the shell's flat bottom and 0.27 mm below it. The shell comes with big
   // unsplit faces and rounded edges, or split to quads of 3.6 mm. The weld closes or gives up, never crashes,
   // and looks up an exact distance a bounded number of times.
   const glm::vec3 shell_low(-41.f, -41.8f, 0.f), shell_high(41.f, 41.8f, 16.8f), cover_low(-29.5f, 4.5f, -0.27f),
      cover_high(29.5f, 29.5f, 0.33f);
   size_t lookups = 0;
   const auto shell = [=, &lookups](glm::vec3 p) { return ++lookups, roundedBox(p, shell_low, shell_high, 1.9f); };
   const auto cover = [=, &lookups](glm::vec3 p) { return ++lookups, roundedBox(p, cover_low, cover_high, 0.35f); };
   const auto shell_grid = sampled(shell, shell_low - 1.f, shell_high + 1.f, 0.3f);
   const auto cover_grid = sampled(cover, cover_low - 1.f, cover_high + 1.f, 0.1f);
   for (const glm::ivec3 cells : {glm::ivec3(1, 1, 1), glm::ivec3(3, 3, 2), glm::ivec3(23, 23, 5)})
   {
      for (const bool exact : {false, true})
      {
         const WeldPiece a{
            1,
            onto(boxMesh(shell_low, shell_high, cells), SolidField::of(shell)),
            exact ? SolidField::of(shell) : SolidField::of(shell_grid)
         };
         const WeldPiece b{
            2,
            onto(boxMesh(cover_low, cover_high, glm::ivec3(16, 7, 1)), SolidField::of(cover)),
            exact ? SolidField::of(cover) : SolidField::of(cover_grid)
         };
         lookups = 0;
         const auto welded = weldOverlap(a, b);
         std::printf(
            "    battery cover, shell %d x %d x %d %s: %s, %zu exact lookups\n",
            cells.x,
            cells.y,
            cells.z,
            exact ? "exact" : "grids",
            welded ? "closed" : "open",
            lookups
         );
         CHECK(lookups < most_exact_lookups);
         CHECK(!welded || welded->triangulate().isWatertight());
      }
   }
}

TEST_CASE(weldingRandomThinCoversOntoShellsNeverCrashesNorTakesLong)
{
   // Thin covers of random sizes lying flush with, sunk into or standing just off the bottom of a rounded shell, on
   // grids or exact, welded sharp and smooth: a bridge that cannot close falls back or gives up, never crashes, and
   // looks up distances a bounded number of times. The third of them crashed when a pairing of two flush openings ran
   // back to the start.
   uint32_t seed = 12345;
   const auto random = [&](float low, float high)
   {
      seed = seed * 1664525u + 1013904223u;
      return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
   };
   constexpr int rounds = 12;
   int sharp_closed = 0, smooth_closed = 0;
   size_t lookups = 0;
   for (int round = 0; round < rounds; ++round)
   {
      const glm::vec3 shell_low(-20.f, -20.f, 0.f), shell_high(20.f, 20.f, random(4.f, 12.f));
      const float shell_round = random(0.f, 2.f), cover_round = random(0.f, 0.4f);
      const float inside = random(-0.1f, 0.5f), thick = random(0.3f, 1.2f);
      const glm::vec3 cover_low(random(-22.f, 0.f), random(-22.f, 0.f), inside - thick);
      const glm::vec3 cover_high(cover_low.x + random(3.f, 25.f), cover_low.y + random(3.f, 25.f), inside);
      const auto shell = [=, &lookups](glm::vec3 p) { return ++lookups, roundedBox(p, shell_low, shell_high, shell_round); };
      const auto cover = [=, &lookups](glm::vec3 p) { return ++lookups, roundedBox(p, cover_low, cover_high, cover_round); };
      const bool grids = random(0.f, 1.f) < 0.5f;
      const auto shell_grid = grids ? sampled(shell, shell_low - 1.f, shell_high + 1.f, 0.3f) : DistanceGrid{};
      const auto cover_grid = grids ? sampled(cover, cover_low - 1.f, cover_high + 1.f, 0.1f) : DistanceGrid{};
      const glm::ivec3 cells(static_cast<int>(random(1.f, 14.f)), static_cast<int>(random(1.f, 14.f)), static_cast<int>(random(1.f, 4.f)));
      const glm::ivec3 cover_cells(static_cast<int>(random(1.f, 12.f)), static_cast<int>(random(1.f, 12.f)), 1);
      const WeldPiece a{
         1, onto(boxMesh(shell_low, shell_high, cells), SolidField::of(shell)), grids ? SolidField::of(shell_grid) : SolidField::of(shell)
      };
      const WeldPiece b{
         2,
         onto(boxMesh(cover_low, cover_high, cover_cells), SolidField::of(cover)),
         grids ? SolidField::of(cover_grid) : SolidField::of(cover)
      };
      lookups = 0;
      const auto welded = weldOverlap(a, b);
      const auto blended = blendOverlap(a, b, Join::Unite, Blend::Smooth, 0.45f);
      if (grids)
      {
         // Reads of a grid are not counted, so the same samples are welded once more through a function that counts.
         const WeldPiece counted_a{1, a.mesh, countedField(shell_grid, lookups)}, counted_b{2, b.mesh, countedField(cover_grid, lookups)};
         weldOverlap(counted_a, counted_b);
         blendOverlap(counted_a, counted_b, Join::Unite, Blend::Smooth, 0.45f);
      }
      std::printf(
         "    random cover %d %s: sharp %s, smooth %s, %zu lookups\n",
         round,
         grids ? "grids" : "exact",
         welded ? "closed" : "open",
         blended ? "closed" : "open",
         lookups
      );
      sharp_closed += welded ? 1 : 0;
      smooth_closed += blended ? 1 : 0;
      CHECK(lookups < (grids ? most_sampled_lookups : most_exact_lookups));
      CHECK(!welded || welded->triangulate().isWatertight());
      CHECK(!blended || blended->triangulate().isWatertight());
   }
   // Ten close sharp and eight smooth; two fewer may, as another compiler rounds differently.
   CHECK(sharp_closed >= 8);
   CHECK(smooth_closed >= 6);
}
