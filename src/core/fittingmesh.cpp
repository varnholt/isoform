#include "core/fittingmesh.h"

#include <algorithm>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <numbers>

#include "core/partbodies.h"
#include "core/partbuilder.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;
}

std::optional<PolygonMesh> hoseFittingMesh(const PartValues& values, int wanted)
{
   const float hose = 0.5f * values[0];
   const int barbs = static_cast<int>(wholeNumber(values[1]));
   const float major = 0.5f * values[2];
   const float length = values[3];
   const bool threaded = values[4] > 0.5f;
   const float pitch = 0.2f * major;
   const float radius = threaded ? major - 0.5412659f * pitch : major;
   const float start = 0.5f * pitch - length;
   const float flats = 2.6f * std::max(major, hose);
   const float rim = 0.475f * flats;
   const float base = 0.4f * flats;
   const float bore = std::min(0.68f * hose, 0.68f * major);
   const float root = 0.94f * hose;
   const float crest = 1.12f * hose;
   const float step = 1.1f * hose;
   // the thread's ends need edges that are short against the pitch, which is the same for every size
   PartBuilder builder(std::max(roundedTo(wanted, 12), threaded ? 60 : 24));
   const auto mouth = builder.ring(bore, -length);
   builder.start(mouth);
   builder.along({{radius - 0.5f * pitch, -length}, {radius, start}});
   if (threaded)
   {
      const int turns = static_cast<int>(std::floor(length / pitch - 1.6f));
      builder.thread({radius, major, pitch, start, turns}, false);
      builder.to(builder.ring(radius, start + pitch * static_cast<float>(turns + 1)));
   }
   builder.along({{radius, 0.f}, {rim, 0.f}});
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, base, 1.f));
   builder.along({{rim, base}, {root, base}});
   float low = base + 0.5f * step;
   for (int i = 0; i < barbs; ++i)
   {
      builder.along({{root, low}, {crest, low}, {crest, low + 0.1f * step}, {root, low + 0.9f * step}});
      low += step;
   }
   builder.along({{root, low}, {bore, low}});
   builder.to(mouth);
   return builder.take();
}

std::optional<PolygonMesh> pressureGaugeMesh(const PartValues& values, int wanted)
{
   const float outer = 0.5f * values[0];
   const float depth = values[1];
   const float piece = values[4];
   const float edge = std::min(0.04f * outer, 0.1f * depth);
   const float inside = 0.86f * outer;
   const float face = depth - std::min(0.16f * outer, 0.4f * depth);
   const int segments = roundedTo(wanted, 12);
   PartBuilder builder(segments);
   if (piece < 1.5f)
   {
      const float body = 0.94f * outer;
      const float band = 0.55f * depth;  // where the bezel begins
      const auto back = builder.ring(body - 2.f * edge, 0.f);
      builder.roundCap(back, body - 2.f * edge, true);
      builder.start(back);
      builder.along(
         {{body, 2.f * edge},
          {body, band},
          {outer, band},
          {outer, depth - edge},
          {outer - edge, depth},
          {inside + edge, depth},
          {inside, depth - edge},
          {inside, face}}
      );
      builder.roundCap(builder.last(), inside, false);
      // the connection below: a stem with a hexagon, built along z and laid along -y
      const float stem = std::min(0.17f * outer, 0.3f * depth);
      const auto down = [&](const glm::vec3& point) { return glm::vec3(point.x, -point.z, 0.45f * depth + point.y); };
      const float end = outer + values[2];
      builder.append(roundBody({{stem, 0.9f * outer}, {stem, end - 0.3f * stem}, {0.7f * stem, end}}, segments, down));
      const float flats = 2.6f * stem;
      const float rim = 0.475f * flats;
      PartBuilder nut(segments);
      const float low = outer + 0.1f * values[2];
      const float high = outer + 0.45f * values[2];
      const auto first = nut.ring(rim, low);
      nut.roundCap(first, rim, true);
      nut.start(first);
      nut.to(nut.chamferedHexagon(flats, rim, low, -1.f));
      nut.to(nut.chamferedHexagon(flats, rim, high, 1.f));
      nut.to(nut.ring(rim, high));
      nut.roundCap(nut.last(), rim, false);
      for (auto& point : nut.positions())
      {
         point = down(point);
      }
      builder.append(nut.take());
   }
   if ((piece < 0.5f) || (piece > 1.5f))
   {
      const float lift = 0.02f * outer;
      const auto turnedBox = [&](const glm::vec3& centre, const glm::vec3& half, float angle)
      {
         auto box = boxMesh(centre, half);
         const auto up = onCircle(0.25f * tau - angle);
         for (auto& point : box.positions)
         {
            point = {point.y * up.x + point.x * up.y, point.y * up.y - point.x * up.x, point.z};
         }
         builder.append(box);
      };
      for (int i = -5; i <= 5; ++i)
      {
         turnedBox({0.f, 0.72f * outer, face}, {0.018f * outer, 0.07f * outer, lift}, 0.075f * tau * static_cast<float>(i));
      }
      const float level = face + 0.055f * outer;
      turnedBox({0.f, 0.2f * outer, level}, {0.022f * outer, 0.38f * outer, 0.5f * lift}, glm::radians(values[3]));
      const float hub = 0.08f * outer;
      builder.append(roundBody(
         {{hub, face - lift}, {hub, level + lift}, {0.7f * hub, level + 1.8f * lift}}, 24, [](const glm::vec3& point) { return point; }
      ));
   }
   return builder.take();
}
