#include "core/partbodies.h"

#include <cmath>

#include "core/partvalues.h"

PolygonMesh roundBody(const std::vector<glm::vec2>& outline, int segments, const std::function<glm::vec3(const glm::vec3&)>& place)
{
   PartBuilder builder(segments);
   const auto first = builder.ring(outline.front().x, outline.front().y);
   builder.roundCap(first, outline.front().x, true);
   builder.start(first);
   builder.along(outline);
   builder.roundCap(builder.last(), outline.back().x, false);
   for (auto& point : builder.positions())
   {
      point = place(point);
   }
   return builder.take();
}

PolygonMesh plainNut(float bore, float flats, float low, float high, int segments)
{
   PartBuilder builder(segments);
   const float rim = 0.475f * flats;
   const auto mouth = builder.ring(bore, low);
   builder.start(mouth);
   builder.to(builder.ring(rim, low));
   builder.to(builder.chamferedHexagon(flats, rim, low, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, high, 1.f));
   builder.to(builder.ring(rim, high));
   builder.to(builder.ring(bore, high));
   builder.to(mouth);
   return builder.take();
}

PolygonMesh boxMesh(const glm::vec3& centre, const glm::vec3& half)
{
   PartBuilder builder(4);
   const auto ring = [&](float side)
   {
      return builder.placedRing(
         [&](int i)
         {
            const bool left = (i == 1) || (i == 2);
            return centre + half * glm::vec3(left ? -1.f : 1.f, (i > 1) ? -1.f : 1.f, side);
         }
      );
   };
   builder.start(ring(-1.f));
   builder.gridCap(builder.last(), 1, true);
   builder.to(ring(1.f));
   builder.gridCap(builder.last(), 1, false);
   return builder.take();
}

void closeWithDome(PartBuilder& builder, float wide, float ball, float middle)
{
   const float first = std::acos(wide / ball);
   const float last = std::acos(0.5f * wide / ball);
   constexpr int steps = 4;
   for (int i = 1; i <= steps; ++i)
   {
      const auto point = ball * onCircle(glm::mix(first, last, static_cast<float>(i) / static_cast<float>(steps)));
      builder.to(builder.ring(point.x, middle + point.y));
   }
   builder.domeCap(builder.last(), ball, middle);
}
