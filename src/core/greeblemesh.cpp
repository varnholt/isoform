#include "core/greeblemesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <numbers>

#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/roundedbox.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;

/// \brief adds bolt heads on a circle; each reaches a little into the face it sits on.
void addBolts(PartBuilder& builder, int count, float circle, float head, float level, int segments)
{
   for (int i = 0; i < count; ++i)
   {
      const glm::vec3 place(circle * onCircle(tau * static_cast<float>(i) / static_cast<float>(count)), level);
      builder.append(roundBody(
         {{head, -0.2f * head}, {head, 0.5f * head}, {0.7f * head, 0.8f * head}},
         segments,
         [&](const glm::vec3& point) { return point + place; }
      ));
   }
}

}  // namespace

std::optional<PolygonMesh> recessedHandleMesh(const PartValues& values, int wanted)
{
   const auto half = 0.5f * glm::vec2(values[0], values[1]);
   const float least = std::min(half.x, half.y);
   const float frame = std::min(values[3], 0.4f * least);
   const float plate = 0.25f * frame;
   const float edge = 0.4f * plate;
   const float recess = values[2];
   const float wall = 0.2f * frame;
   const float radius = 0.35f * least + frame;
   const auto open = half - frame;
   const float inner = 0.35f * least;
   const float slope = std::min(0.25f * inner, 0.3f * recess);  // the well narrows to its floor
   const int fine = std::clamp(wanted / 12, 1, 5);
   const auto straight = glm::max(glm::ivec2(glm::round(2.f * (half - radius) / (0.35f * least))), 1);
   const RoundedBox box{half, radius, fine, straight};
   const RoundedBox well{open, inner, fine, straight};
   const RoundedBox shell{open + wall, inner + wall, fine, straight};
   PartBuilder builder(box.segments());
   const float ground = -recess;
   const auto bottom = shell.ring(builder, slope, ground - wall);
   shell.cap(builder, bottom, slope, ground - wall, true);
   builder.start(bottom);
   builder.to(shell.ring(builder, 0.f, slope - recess - wall));
   builder.to(shell.ring(builder, 0.f, 0.f));
   builder.to(box.ring(builder, 0.f, 0.f));
   builder.to(box.ring(builder, 0.f, plate - edge));
   builder.to(box.ring(builder, edge, plate));
   builder.to(well.ring(builder, 0.f, plate));
   builder.to(well.ring(builder, 0.f, slope - recess));
   builder.to(well.ring(builder, slope, ground));
   well.cap(builder, builder.last(), slope, ground, false);
   const float bar = std::min(0.5f * values[4], std::min(0.3f * open.y, 0.35f * recess));
   const float reach = open.x + 0.5f * wall;
   builder.append(roundBody(
      {{bar, -reach}, {bar, 0.f}, {bar, reach}},
      roundedTo(wanted, 12),
      [&](const glm::vec3& point) { return glm::vec3(point.z, point.x, point.y - bar); }
   ));
   return builder.take();
}

std::optional<PolygonMesh> thrusterNozzleMesh(const PartValues& values, int wanted)
{
   const float mouth = 0.5f * values[0];
   const float length = values[1];
   const float throat = std::min(0.5f * values[2], 0.7f * mouth);
   const int bands = static_cast<int>(wholeNumber(values[3]));
   const float wall = 0.05f * mouth;
   const float flange = std::max(0.6f * mouth, 1.5f * throat);
   const float chamber = 0.76f * flange;
   const float plate = 0.05f * length;
   const float neck = 0.3f * length;
   const int segments = roundedTo(wanted, 12);
   constexpr int steps = 16;
   const auto bell = [&](int step)
   {
      const float share = static_cast<float>(step) / static_cast<float>(steps);
      return glm::vec2(glm::mix(throat, mouth, share * (1.7f - 0.7f * share)), glm::mix(neck, length, share));
   };
   PartBuilder builder(segments);
   const auto foot = builder.ring(flange, 0.f);
   builder.roundCap(foot, flange, true);
   builder.start(foot);
   builder.along({{flange, plate}, {chamber, plate}, {chamber, 0.2f * length}, {throat + wall, neck}});
   for (int step = 1; step <= steps; ++step)
   {
      builder.along({bell(step) + glm::vec2(wall, 0.f)});
   }
   for (int step = steps; step >= 0; --step)
   {
      builder.along({bell(step)});
   }
   builder.roundCap(builder.last(), throat, false);
   for (int i = 0; i < bands; ++i)
   {
      // bands sit on the bell's lines, evenly spread between the neck and the mouth
      const float place = static_cast<float>(steps) * (static_cast<float>(i) + 1.f) / static_cast<float>(bands + 1);
      const int step = std::min(static_cast<int>(place), steps - 1);
      const auto middle = glm::mix(bell(step), bell(step + 1), place - static_cast<float>(step));
      const float half = 0.012f * length;
      const float outside = middle.x + 2.2f * wall;
      PartBuilder band(segments);
      band.loop(
         {{middle.x + 0.6f * wall, middle.y - half},
          {outside, middle.y - half},
          {outside, middle.y + half},
          {middle.x + 0.6f * wall, middle.y + half}}
      );
      builder.append(band.take());
   }
   addBolts(builder, 8, 0.5f * (chamber + flange), 0.28f * (flange - chamber), plate, 12 * std::clamp(wanted / 48, 1, 2));
   return builder.take();
}

std::optional<PolygonMesh> sensorDomeMesh(const PartValues& values, int wanted)
{
   const float outer = 0.5f * values[0];
   const int bolts = static_cast<int>(wholeNumber(values[1]));
   const float piece = values[3];
   const float edge = 0.03f * outer;
   const float plate = 0.12f * outer;
   const float collar = 0.76f * outer;
   const float rim = 0.3f * outer;
   const float ball = 0.68f * outer;
   const int segments = roundedTo(wanted, 12);
   PartBuilder builder(segments);
   if (piece < 1.5f)
   {
      const auto foot = builder.ring(outer, 0.f);
      builder.roundCap(foot, outer, true);
      builder.start(foot);
      builder.along(
         {{outer, plate - edge},
          {outer - edge, plate},
          {collar, plate},
          {collar, rim - edge},
          {collar - edge, rim},
          {ball + 0.01f * outer, rim},
          {ball + 0.01f * outer, plate}}
      );
      builder.roundCap(builder.last(), ball + 0.01f * outer, false);
      addBolts(builder, bolts, 0.5f * (outer + collar), 0.2f * (outer - collar), plate, 12 * std::clamp(wanted / 48, 1, 2));
   }
   if ((piece < 0.5f) || (piece > 1.5f))
   {
      const auto low = builder.ring(ball, plate);
      builder.roundCap(low, ball, true);
      builder.start(low);
      builder.along({{ball, rim}});
      for (int i = 1; i <= 4; ++i)
      {
         const auto point = ball * onCircle(tau * static_cast<float>(i) / 24.f);
         builder.to(builder.ring(point.x, rim + point.y));
      }
      builder.domeCap(builder.last(), ball, rim);
      // the eye: a short tube with a lens at its bottom, pointing out of the ball
      const float eye = 0.24f * outer;
      const float tilt = glm::radians(values[2]);
      builder.append(roundBody(
         {{eye, 0.5f * ball},
          {eye, 1.06f * ball - edge},
          {eye - edge, 1.06f * ball},
          {0.8f * eye, 1.06f * ball},
          {0.55f * eye, 0.99f * ball}},
         segments,
         [&](const glm::vec3& point)
         {
            return glm::vec3(
               point.x, point.y * std::cos(tilt) - point.z * std::sin(tilt), rim + point.y * std::sin(tilt) + point.z * std::cos(tilt)
            );
         }
      ));
   }
   return builder.take();
}
