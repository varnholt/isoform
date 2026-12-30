#include "core/propmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <tuple>

#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/partvalues.h"
#include "core/roundedbox.h"

namespace
{
constexpr float pi = std::numbers::pi_v<float>;
constexpr float tau = 2.f * pi;

using Place = std::function<glm::vec3(const glm::vec3&)>;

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

/// \brief machineVary() in shaders/machineparts.glsl.
float vary(int piece, float seed, float which)
{
   const auto i = static_cast<float>(piece);
   const float x = 0.6180340f * (i + 1.f) + 0.7548777f * seed + 0.3819660f * which * (i + 2.f);
   return x - std::floor(x);
}

/// \brief a domed rivet head on z = 0, machineRivet() in shaders/machineparts.glsl, moved to its place.
PolygonMesh rivetMesh(float head, float depth, const Place& place)
{
   constexpr int segments = 12;
   constexpr int steps = 4;
   const float ball = 1.1333333f * head;
   const float middle = -0.5333333f * head;
   const float first = std::asin((-depth - middle) / ball);
   const float last = pi / 3.f;
   PartBuilder builder(segments);
   const auto rim = builder.ring(ball * std::cos(first), -depth);
   builder.roundCap(rim, ball * std::cos(first), true);
   builder.start(rim);
   for (int i = 1; i <= steps; ++i)
   {
      const auto point = ball * onCircle(glm::mix(first, last, share(i, steps)));
      builder.to(builder.ring(point.x, middle + point.y));
   }
   builder.domeCap(builder.last(), ball, middle);
   for (auto& point : builder.positions())
   {
      point = place(point);
   }
   return builder.take();
}

/// \brief the shape of a barrel's side: a parabola from the ends to the belly.
struct Belly
{
   float radius;
   float belly;
   float height;

   float at(float z) const
   {
      const float u = 2.f * z / height - 1.f;
      return belly - (belly - radius) * u * u;
   }

   float lean(float z) const
   {
      return -4.f * (belly - radius) * (2.f * z / height - 1.f) / height;
   }

   /// \brief rows of quads that keep a stretch of the side round.
   int rows(float from, float to) const
   {
      const float turn = std::abs(std::atan(lean(to)) - std::atan(lean(from)));
      return std::clamp(static_cast<int>(std::ceil(turn / 0.09f)), 1, 16);
   }
};

/// \brief a point at an angle from the front (-y), counter-clockwise from above.
glm::vec3 fromFront(float radius, float angle, float z)
{
   return {radius * std::sin(angle), -radius * std::cos(angle), z};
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

std::optional<PolygonMesh> boardsMesh(const PartValues& values, int)
{
   const float width = values[0];
   const float height = values[1];
   const float thickness = values[2];
   const int count = static_cast<int>(wholeNumber(values[3]));
   const float space = std::min(values[4], 0.5f * width / static_cast<float>(count));
   const float wide = (width - space * static_cast<float>(count - 1)) / static_cast<float>(count);
   const float bevel = std::min(values[5], 0.25f * std::min({wide, thickness, height}));
   const float cut = std::min(values[6], 0.1f * height);
   const float sunk = 0.3f * std::min(values[6], thickness);
   const int along = stepsFor(height, 2.f * wide, 12);
   const int across = stepsFor(wide, 2.f * height, 12);
   PartBuilder result(4);
   for (int i = 0; i < count; ++i)
   {
      const float low = cut * vary(i, values[7], 1.f);
      const float high = height - cut * vary(i, values[7], 2.f);
      const float front = thickness - sunk * vary(i, values[7], 3.f);
      const float middle = rowPlace(i, count, wide + space);
      PartBuilder board(2 * (across + along));
      const auto ring = [&](float inset, float out)
      {
         // seen from the front, counter-clockwise from the lower left corner
         return board.placedRing(
            [&](int k)
            {
               const bool back = k >= across + along;
               const int step = back ? k - across - along : k;
               const float u = (step < across) ? share(step, across) : 1.f;
               const float v = (step > across) ? share(step - across, along) : 0.f;
               const glm::vec2 half(0.5f * wide - inset, 0.5f * (high - low) - inset);
               const auto corner = (back ? -1.f : 1.f) * half * (2.f * glm::vec2(u, v) - 1.f);
               return glm::vec3(middle + corner.x, -out, 0.5f * (low + high) + corner.y);
            }
         );
      };
      board.start(ring(bevel, 0.f));
      board.gridCap(board.last(), across, true);
      board.to(ring(0.f, bevel));
      board.to(ring(0.f, front - bevel));
      board.to(ring(bevel, front));
      board.gridCap(board.last(), across, false);
      result.append(board.take());
   }
   return result.take();
}

std::optional<PolygonMesh> stavesMesh(const PartValues& values, int wanted)
{
   const Belly side{values[0], values[1], values[2]};
   const int count = static_cast<int>(wholeNumber(values[4]));
   const float arc = glm::radians(values[7]);
   const float least = std::min(side.radius, side.belly);
   const float half_angle = 0.5f * arc / static_cast<float>(count);
   const float thickness = std::min(values[3], 0.6f * least);
   const float half_wide = (least - thickness) * std::sin(std::min(half_angle, 0.5f * pi));
   const float space = std::min(0.5f * values[5], 0.4f * half_wide);
   const float bevel = std::min({values[6], 0.3f * std::min(thickness, side.height), 0.4f * (half_wide - space)});
   const int inner = std::max(1, static_cast<int>(std::lround(static_cast<float>(wanted) * arc / (tau * static_cast<float>(count)))));
   const int across = inner + 2;
   const int rows = std::max(side.rows(0.f, side.height), 2);
   PartBuilder result(4);
   for (int i = 0; i < count; ++i)
   {
      const float middle = rowPlace(i, count, 2.f * half_angle);
      PartBuilder stave(2 * (across + 1));
      const auto ring = [&](float z, float inset)
      {
         const float outside = side.at(z);
         const auto reach = [&](float radius, float in) { return half_angle - std::asin((space + in) / radius); };
         return stave.placedRing(
            [&](int k)
            {
               if (k > across)  // the inside, back to where the ring started
               {
                  const float radius = outside - thickness;
                  return fromFront(radius, middle + reach(radius, 0.f) * (1.f - 2.f * share(k - across - 1, across)), z);
               }
               if ((k == 0) || (k == across))
               {
                  const float radius = outside - bevel;
                  return fromFront(radius, middle + ((k == 0) ? -1.f : 1.f) * reach(radius, 0.f), z);
               }
               const float radius = outside - inset;
               return fromFront(radius, middle + reach(radius, bevel) * (2.f * share(k - 1, inner) - 1.f), z);
            }
         );
      };
      stave.start(ring(0.f, bevel));
      stave.gridCap(stave.last(), across, true);
      for (int row = 0; row <= rows; ++row)
      {
         stave.to(ring(glm::mix(bevel, side.height - bevel, share(row, rows)), 0.f));
      }
      stave.to(ring(side.height, bevel));
      stave.gridCap(stave.last(), across, false);
      result.append(stave.take());
   }
   return result.take();
}

std::optional<PolygonMesh> hoopMesh(const PartValues& values, int wanted)
{
   const Belly side{values[0], values[1], values[2]};
   const float low = std::clamp(values[3] * side.height - 0.5f * values[4], 0.f, std::max(side.height - values[4], 0.f));
   const float high = std::min(low + values[4], side.height);
   const float tall = high - low;
   const float middle = 0.5f * (low + high);
   const float thickness = std::min(values[5], 0.5f * std::min(side.radius, side.belly));
   const float bevel = 0.25f * std::min(thickness, tall);
   const float arc = glm::radians(values[8]);
   const bool closed = arc >= 6.28f;

   // the section, seen along the hoop: the lower rim inwards, up the inside, the upper rim outwards, down the outside
   const int rows = side.rows(low, high);
   std::vector<glm::vec2> section;
   const auto height = [&](int row) { return glm::mix(low + bevel, high - bevel, share(row, rows)); };
   const auto inside = [&](float z) { section.emplace_back(side.at(z) - 0.25f * thickness, z); };
   section.emplace_back(side.at(low) + thickness - bevel, low);
   inside(low);
   for (int row = 0; row <= rows; ++row)
   {
      inside(height(row));
   }
   inside(high);
   section.emplace_back(side.at(high) + thickness - bevel, high);
   for (int row = rows; row >= 0; --row)
   {
      section.emplace_back(side.at(height(row)) + thickness, height(row));
   }

   const int steps = std::max(3, static_cast<int>(std::lround(static_cast<float>(wanted) * arc / tau)));
   PartBuilder builder(static_cast<int>(section.size()));
   const auto ring = [&](int step)
   {
      const float angle = arc * (share(step, steps) - 0.5f);
      return builder.placedRing(
         [&](int k)
         {
            const auto& point = section[static_cast<size_t>(k)];
            return fromFront(point.x, angle, point.y);
         }
      );
   };
   const auto first = ring(0);
   builder.start(first);
   if (!closed)
   {
      builder.gridCap(first, 1, true);
   }
   for (int step = 1; step < steps; ++step)
   {
      builder.to(ring(step));
   }
   builder.to(closed ? first : ring(steps));
   if (!closed)
   {
      builder.gridCap(builder.last(), 1, false);
   }

   const int count = static_cast<int>(wholeNumber(values[6]));
   const float head = std::min(0.16f * tall, 1.6f * thickness);
   const float seat = side.at(middle) + thickness;
   float sector = arc / static_cast<float>(std::max(count, 1));
   if (values[7] < 0.5f)
   {
      sector = std::min(sector, 3.4f * head / seat);
   }
   const auto out = glm::normalize(glm::vec2(1.f, -side.lean(middle)));
   for (int i = 0; i < count; ++i)
   {
      const float angle = rowPlace(i, count, sector);
      builder.append(rivetMesh(
         head,
         std::min(0.5f * thickness, head),
         [&](const glm::vec3& point)
         {
            const float radius = seat + point.z * out.x - point.x * out.y;
            const float z = middle + point.z * out.y + point.x * out.x;
            return fromFront(radius, angle, z) + point.y * glm::vec3(std::cos(angle), std::sin(angle), 0.f);
         }
      ));
   }
   return builder.take();
}

std::optional<PolygonMesh> strapMesh(const PartValues& values, int wanted)
{
   const float span = values[0];
   const glm::vec2 half = 0.5f * glm::vec2(span, values[1]);
   const float thickness = values[2];
   const float least = std::min(half.x, half.y);
   const float bevel = 0.25f * std::min(thickness, least);
   const float radius = std::clamp(values[3], 1.2f * bevel, 0.98f * least);
   const int corner = std::clamp(wanted / 8, 1, 6);
   const RoundedBox box{half, radius, corner, {stepsFor(half.x - radius, least, 12), stepsFor(half.y - radius, least, 12)}};
   PartBuilder builder(box.segments());
   const auto rim = box.ring(builder, 0.f, 0.f);
   box.cap(builder, rim, 0.f, 0.f, true);
   builder.start(rim);
   builder.to(box.ring(builder, 0.f, thickness - bevel));
   builder.to(box.ring(builder, bevel, thickness));
   box.cap(builder, builder.last(), bevel, thickness, false);

   const int count = static_cast<int>(wholeNumber(values[4]));
   const float head = std::min({0.5f * values[5], 0.7f * least, 0.4f * span / static_cast<float>(std::max(count, 1))});
   const float pitch = (count > 1) ? std::max((span - 2.f * half.y) / static_cast<float>(count - 1), 2.2f * head) : 1.f;
   for (int i = 0; i < count; ++i)
   {
      const glm::vec3 place(rowPlace(i, count, pitch), 0.f, thickness);
      builder.append(rivetMesh(head, std::min(0.5f * thickness, head), [&](const glm::vec3& point) { return point + place; }));
   }
   return builder.take();
}

std::optional<PolygonMesh> cornerGuardMesh(const PartValues& values, int wanted)
{
   const float size = values[0];
   const float thickness = std::min(values[1], 0.4f * size);
   const float radius = std::min(values[2], thickness + 0.3f * size);
   const float flat = thickness - radius;
   const auto place = [](const glm::vec3& point) { return glm::vec3(point.y, -point.x, point.z); };

   // the lines of a grid on each leg: along the flat part, then round the corner
   constexpr int flat_steps = 4;
   const int round_steps = std::clamp(wanted / 16, 2, 4);
   const int last = flat_steps + round_steps;
   std::vector<float> lines;
   for (int i = 0; i <= last; ++i)
   {
      lines.push_back(
         (i <= flat_steps) ? glm::mix(-size, flat, share(i, flat_steps))
                           : flat + radius * std::tan(0.25f * pi * share(i - flat_steps, round_steps))
      );
   }
   PartBuilder builder(4);
   std::map<std::tuple<int, int, int, bool>, uint32_t> corners;
   const auto vertex = [&](const glm::ivec3& at, bool outside)
   {
      const auto [found, added] = corners.try_emplace({at.x, at.y, at.z, outside}, 0u);
      if (added)
      {
         const glm::vec3 point(lines[static_cast<size_t>(at.x)], lines[static_cast<size_t>(at.y)], lines[static_cast<size_t>(at.z)]);
         const auto over = glm::max(point - flat, glm::vec3(0.f));
         const auto outer = glm::min(point, glm::vec3(flat)) + radius * glm::normalize(over);
         const auto inner = (point - thickness) * (size / (size + thickness));
         found->second = builder.add(place(outside ? outer : inner));
      }
      return found->second;
   };
   for (int axis = 0; axis < 3; ++axis)
   {
      const auto at = [&](int i, int j, bool outside)
      {
         glm::ivec3 place_on_grid(last);
         place_on_grid[(axis + 1) % 3] = i;
         place_on_grid[(axis + 2) % 3] = j;
         return vertex(place_on_grid, outside);
      };
      for (int i = 0; i < last; ++i)
      {
         for (int j = 0; j < last; ++j)
         {
            for (const bool outside : {true, false})
            {
               builder.face(at(i, j, outside), at(i + 1, j, outside), at(i + 1, j + 1, outside), at(i, j + 1, outside), !outside);
            }
         }
         builder.face(at(0, i, true), at(0, i + 1, true), at(0, i + 1, false), at(0, i, false), false);
         builder.face(at(i + 1, 0, true), at(i, 0, true), at(i, 0, false), at(i + 1, 0, false), false);
      }
   }
   if (values[3] > 0.5f)
   {
      const float head = 0.11f * size;
      for (int axis = 0; axis < 3; ++axis)
      {
         builder.append(rivetMesh(
            head,
            std::min(0.5f * thickness, head),
            [&](const glm::vec3& point)
            {
               const auto top = point + glm::vec3(-0.55f * size, -0.55f * size, thickness);
               glm::vec3 turned;
               turned[(axis + 1) % 3] = top.x;
               turned[(axis + 2) % 3] = top.y;
               turned[axis] = top.z;
               return place(turned);
            }
         ));
      }
   }
   return builder.take();
}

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
