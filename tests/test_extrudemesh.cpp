#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <set>
#include <utility>
#include "check.h"
#include "core/extrudemesh.h"

namespace
{
SceneObject extrusion()
{
   SceneObject o;
   NodeInstance mod;
   mod.type_id = "extrude";
   mod.values = {{3.2f, 0, 0}, {0, 0, 0}, {0, 0, 0}, {1, 0, 0}};
   o.modifiers.push_back(mod);
   return o;
}
}  // namespace

TEST_CASE(crossGridsPreserveInsideCorners)
{
   auto o = extrusion();
   o.shape.type_id = "cross";
   for (float r : {0.f, 1.2f})
   {
      o.shape.values = {{21, 0, 0}, {7, 0, 0}, {r, 0, 0}};
      const auto m = extrudeMesh(o);
      CHECK(m.has_value());
      if (!m)
      {
         continue;
      }
      auto triangles = m->triangulate();
      CHECK(triangles.isWatertight());
      const double area = 2 * 21 * 7 - 7 * 7 - 2 * (4 - std::acos(-1.)) * r * r;
      CHECK(std::abs(triangles.volume() / 3.2 - area) < 0.2);
      for (float x : {-3.5f, 3.5f})
      {
         for (float y : {-3.5f, 3.5f})
         {
            for (float z : {-1.6f, 1.6f})
            {
               CHECK(std::count(m->positions.begin(), m->positions.end(), glm::vec3(x, y, z)) == 1);
            }
         }
      }
   }
}

TEST_CASE(extrudedOutlineHasRoundedCapLoops)
{
   auto o = extrusion();
   o.shape.type_id = "outline";
   o.shape.points = {{-10, -5, 0}, {10, -5, 0}, {10, 5, 0}, {-10, 5, 0}};
   o.modifiers[0].values[1].x = 1;
   auto m = extrudeMesh(o);
   CHECK(m && m->triangulate().isWatertight());
   if (!m)
   {
      return;
   }
   std::set<float> heights;
   for (auto p : m->positions)
   {
      heights.insert(p.z);
   }
   CHECK(heights.size() == 14);
   CHECK(std::ranges::all_of(m->faces, [](auto f) { return f.quad(); }));
   CHECK(std::ranges::any_of(m->positions, [](auto p) { return glm::length(p - glm::vec3(9, 4, 1.6f)) < 1e-4f; }));
   o.modifiers[0].values[2].x = 0.2f;
   CHECK(!extrudeMesh(o));
   // the polygon builder knows no bevel: such a part is meshed from its field instead of losing the bevel
   o.modifiers[0].values[2].x = 0.0f;
   o.modifiers[0].values.resize(5);
   CHECK(extrudeMesh(o));
   o.modifiers[0].values[4].x = 0.5f;
   CHECK(!extrudeMesh(o));
}

TEST_CASE(rectangleGridFollowsDimensions)
{
   auto o = extrusion();
   o.shape.type_id = "rectangle";
   o.shape.values = {{32, 32, 0}, {2.2f, 0, 0}};
   auto m = extrudeMesh(o);
   CHECK(m && m->triangulate().isWatertight());
   if (!m)
   {
      return;
   }
   CHECK(std::abs(m->triangulate().volume() / 3.2 - (1024 - (4 - std::acos(-1.)) * 2.2 * 2.2)) < 0.2);
}

TEST_CASE(windowedPanelIsClosedQuadsWithTheWindowCutOut)
{
   // A 40 x 30 panel, 2 thick with corners of radius 3 in four steps each, and a 20 x 10 window: once as a pocket
   // 1.5 deep, once through.
   const double rounded = 40 * 30 - 4 * 3 * 3 * (1 - 2 * std::sin(std::acos(-1.) / 8));
   // With an edge length, the long sides are split into quads about that long; the shape stays the same.
   for (const auto [floor, edge] : {std::pair{0.5f, 0.f}, {0.f, 0.f}, {0.5f, 5.f}, {0.f, 5.f}})
   {
      auto m = windowedPanel({40, 30}, 3, 0, 2, 0, {{-12, -4}, {8, 6}, floor}, edge);
      CHECK(m.has_value());
      if (!m)
      {
         return;
      }
      CHECK(std::ranges::all_of(m->faces, [](const PolygonFace& f) { return f.quad(); }));
      const auto triangles = m->triangulate();
      CHECK(triangles.isWatertight());
      CHECK(std::abs(triangles.volume() - (rounded * 2 - 20 * 10 * (2 - floor))) < 0.5);
      if (edge > 0)
      {
         // Unsplit, the long sides are single 34 mm quads; split, the longest edge is a mitre across a corner of the
         // frame (16 mm from the panel's bottom right to the window's).
         float longest = 0;
         for (const auto& f : m->faces)
         {
            for (int k = 0; k < 4; k++)
            {
               longest = std::max(longest, glm::distance(m->positions[f.corners[k]], m->positions[f.corners[(k + 1) % 4]]));
            }
         }
         CHECK(longest < 17);
      }
   }
   // A window reaching past the flat top is refused, not meshed into a broken frame.
   CHECK(!windowedPanel({40, 30}, 3, 0, 2, 0, {{-12, -4}, {8, 6}, 2.f}).has_value());
}
