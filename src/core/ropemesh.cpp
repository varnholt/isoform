#include "core/ropemesh.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/partbuilder.h"
#include "core/partvalues.h"

namespace
{
constexpr float pi = std::numbers::pi_v<float>;
constexpr float tau = 2.f * pi;

float share(int step, int steps)
{
   return static_cast<float>(step) / static_cast<float>(steps);
}

/// \brief place of a row's piece, for evenly spaced pieces round 0.
float rowPlace(int piece, int count, float pitch)
{
   return pitch * (static_cast<float>(piece) - 0.5f * static_cast<float>(count - 1));
}

/// \brief how many quads cover a length so that each is about `size` long.
int stepsFor(float length, float size, int most)
{
   return static_cast<int>(std::clamp(std::round(length / size), 1.f, static_cast<float>(most)));
}

/// \brief the bend of a hanging chain or rope: an arc in the xz plane whose lowest point is the origin.
struct Hang
{
   float radius;  //!< 0: straight

   /// \param along distance along the arc
   /// \param side the point beside it: y, and up towards the arc's centre
   glm::vec3 at(float along, const glm::vec2& side) const
   {
      if (radius <= 0.f)
      {
         return {along, side.x, side.y};
      }
      const float angle = along / radius;
      return {(radius - side.y) * std::sin(angle), side.x, radius - (radius - side.y) * std::cos(angle)};
   }
};
}  // namespace

std::optional<PolygonMesh> chainMesh(const PartValues& values, int wanted)
{
   const int count = static_cast<int>(wholeNumber(values[0]));
   const float span = values[1];
   const float width = values[2];
   const float wire = std::min({values[3], 0.29f * width, 0.2f * span});
   const float bend = 0.5f * (width - wire);
   const float straight = std::max(0.5f * (span - width), 0.f);
   const float pitch = 2.f * (straight + bend) - 1.02f * wire;
   const float step_angle = glm::radians(values[4]) / static_cast<float>(count);
   const bool hangs = step_angle > 1e-3f;
   const float ring_radius = hangs ? 0.5f * pitch / std::sin(0.5f * step_angle) : 0.f;

   const int round = std::clamp(roundedTo(wanted, 2), 6, 16);
   const int half_turn = std::max(4, static_cast<int>(std::lround(0.35f * static_cast<float>(round) * bend / wire)));
   const int side = (straight > 0.05f * bend) ? stepsFor(2.f * straight, 3.f * wire, 6) : 0;
   PartBuilder builder(round);
   for (int i = 0; i < count; ++i)
   {
      const float at = rowPlace(i, count, 1.f);
      const float angle = step_angle * at;
      const auto place = [&](glm::vec3 point)
      {
         if (i % 2 == 1)
         {
            point = {point.x, -point.z, point.y};
         }
         if (!hangs)
         {
            return point + glm::vec3(pitch * at, 0.f, 0.f);
         }
         const float up = point.z - ring_radius;
         return glm::vec3(
            point.x * std::cos(angle) - up * std::sin(angle), point.y, point.x * std::sin(angle) + up * std::cos(angle) + ring_radius
         );
      };
      const auto section = [&](float centre, float turn)
      {
         // round the link counter-clockwise from above, the wire's section counter-clockwise as seen from its far end
         const auto out = onCircle(turn);
         return builder.placedRing(
            [&](int k)
            {
               const auto point = 0.5f * wire * onCircle(-tau * share(k, round));
               const auto plan = glm::vec2(centre, 0.f) + (bend + point.x) * out;
               return place({plan, point.y});
            }
         );
      };
      std::vector<Ring> rings;
      for (const float end : {1.f, -1.f})
      {
         const float start = (end > 0.f) ? -0.5f * pi : 0.5f * pi;
         const int steps = (side > 0) ? half_turn : half_turn - 1;
         for (int step = 0; step <= steps; ++step)
         {
            rings.push_back(section(end * straight, start + pi * share(step, half_turn)));
         }
         for (int step = 1; step < side; ++step)
         {
            rings.push_back(section(end * straight * (1.f - 2.f * share(step, side)), start + pi));
         }
      }
      builder.start(rings.back());
      for (const auto& ring : rings)
      {
         builder.to(ring);
      }
   }
   return builder.take();
}

std::optional<PolygonMesh> ropeMesh(const PartValues& values, int wanted)
{
   const float span = values[0];
   const float diameter = values[1];
   const int strands = static_cast<int>(wholeNumber(values[2]));
   const float half_sector = pi / static_cast<float>(strands);
   const float overlap = 2.05f * std::sin(half_sector);
   const float middle = 0.5f * diameter / (1.f + overlap);
   const float strand = middle * overlap;
   const float bow = std::min(glm::radians(values[5]), span / (1.2f * diameter));
   const Hang hang{(bow > 1e-3f) ? span / bow : 0.f};
   const float turn = tau / std::max(values[3], 2.5f * diameter);

   // each strand shows the arc up to where it meets the next one
   const auto valley = std::sqrt(strand * strand - std::pow(middle * std::sin(half_sector), 2.f));
   const float reach = std::atan2(
      std::sin(half_sector) * (middle * std::cos(half_sector) + valley),
      std::cos(half_sector) * (middle * std::cos(half_sector) + valley) - middle
   );
   const int arc = 2 * std::clamp(wanted / (2 * strands), 2, 6);
   const int segments = strands * arc;
   const int steps = std::clamp(static_cast<int>(std::ceil(span * std::max(turn / 0.35f, bow / (span * 0.2f)))), 2, 2000);
   PartBuilder builder(segments);
   const auto ring = [&](float along, float shrink)
   {
      return builder.placedRing(
         [&](int k)
         {
            const float direction = 2.f * half_sector * static_cast<float>(k / arc) + turn * along;
            const float on_strand = reach * (2.f * share(k % arc, arc) - 1.f);
            auto point = middle * onCircle(direction) + strand * onCircle(direction + on_strand);
            if (shrink > 0.f)
            {
               point = shrink * 0.5f * diameter * glm::normalize(point);
            }
            return hang.at(along, point);
         }
      );
   };
   const auto close = [&](const Ring& rim, float along, bool bottom)
   {
      const auto inner = ring(along, 0.5f);
      if (bottom)
      {
         builder.join(inner, rim);
      }
      else
      {
         builder.join(rim, inner);
      }
      builder.gridCap(inner, segments / 4, bottom);
   };
   builder.start(ring(-0.5f * span, 0.f));
   close(builder.last(), -0.5f * span, true);
   for (int step = 1; step <= steps; ++step)
   {
      builder.to(ring(span * (share(step, steps) - 0.5f), 0.f));
   }
   close(builder.last(), 0.5f * span, false);
   return builder.take();
}
