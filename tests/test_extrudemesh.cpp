#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <set>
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
