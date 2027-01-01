#include "core/machinemesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/trigonometric.hpp>
#include <numbers>
#include <utility>
#include <vector>

#include "core/beammesh.h"
#include "core/coolingmesh.h"
#include "core/drawnplate.h"
#include "core/electricsmesh.h"
#include "core/panelmesh.h"
#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/partvalues.h"
#include "core/pipemesh.h"
#include "core/ropemesh.h"
#include "core/structuremesh.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;

using Outline = std::vector<glm::vec2>;

using Values = PartValues;

template <size_t Count>
const glm::vec3& chosen(const std::array<glm::vec3, Count>& sizes, float choice)
{
   return sizes[static_cast<size_t>(std::clamp(static_cast<int>(std::lround(choice)), 0, static_cast<int>(Count) - 1))];
}

/// \brief completes an outline that is given above `middle`, from the inside to the outside, by its mirror image.
Outline mirrored(const Outline& upper, float middle)
{
   Outline result;
   for (const auto& point : upper)
   {
      result.emplace_back(point.x, middle - point.y);
   }
   for (auto point = upper.rbegin(); point != upper.rend(); ++point)
   {
      result.emplace_back(point->x, middle + point->y);
   }
   return result;
}

PolygonMesh turned(const Outline& outline, int segments)
{
   PartBuilder builder(segments);
   builder.loop(outline);
   return builder.take();
}

/// \brief a ball made of the six grids of a cube.
PolygonMesh ballMesh(const glm::vec3& centre, float radius, int across)
{
   PartBuilder builder(4 * across);
   const auto count = static_cast<float>(across);
   const auto on_ball = [&](const glm::vec3& cube) { return centre + radius * glm::normalize(cube); };
   // the tangent spreads the rows evenly over the ball
   const auto spread = [count](int i) { return std::tan(0.125f * tau * (2.f * static_cast<float>(i) / count - 1.f)); };
   const auto cubeRing = [&](float z)
   {
      return builder.placedRing(
         [&, z](int i)
         {
            const int side = i / across;
            const float x = spread(i % across);
            const std::array<glm::vec2, 4> corners{{{x, -1.f}, {1.f, x}, {-x, 1.f}, {-1.f, -x}}};
            return on_ball({corners[static_cast<size_t>(side)], z});
         }
      );
   };
   const auto cap = [&](const Ring& rim, bool bottom)
   {
      const auto first = builder.positions().size();
      builder.gridCap(rim, across, bottom);
      size_t next = first;
      for (int b = 1; b < across; ++b)
      {
         for (int a = 1; a < across; ++a)
         {
            builder.positions()[next++] = on_ball({spread(a), spread(b), bottom ? -1.f : 1.f});
         }
      }
   };
   builder.start(cubeRing(-1.f));
   cap(builder.last(), true);
   for (int row = 1; row <= across; ++row)
   {
      builder.to(cubeRing(spread(row)));
   }
   cap(builder.last(), false);
   return builder.take();
}

constexpr std::array<glm::vec3, 10> bearings{
   {{3.f, 10.f, 4.f},
    {4.f, 13.f, 5.f},
    {5.f, 16.f, 5.f},
    {6.f, 19.f, 6.f},
    {8.f, 22.f, 7.f},
    {10.f, 26.f, 8.f},
    {12.f, 28.f, 8.f},
    {15.f, 32.f, 9.f},
    {10.f, 30.f, 9.f},
    {15.f, 35.f, 11.f}}
};

/// \brief bore, outside diameter and width.
glm::vec3 bearingSize(const Values& values)
{
   auto size = chosen(bearings, values[0]);
   size.y = ownSize(values[3], size.y, 1.f, 300.f);
   size.x = ownSize(values[2], size.x, 0.1f * size.y, 0.9f * size.y);
   size.z = ownSize(values[4], size.z, 0.33f * (size.y - size.x), 300.f);
   return size;
}

std::optional<PolygonMesh> bearingMesh(const Values& values, int wanted)
{
   const auto size = bearingSize(values);
   const int segments = roundedTo(wanted, 8);
   const float bore = 0.5f * size.x;
   const float outside = 0.5f * size.y;
   const float gap = outside - bore;
   const float middle = 0.5f * (bore + outside);
   const float high = 0.5f * size.z;
   const float edge = 0.07f * gap;
   const float inner = middle - 0.17f * gap;
   const float outer = middle + 0.17f * gap;
   if (values[1] > 0.5f)
   {
      const float slot = high - 0.25f * size.z;
      const float plate = high - 0.05f * size.z;
      const float slit = inner + 0.05f * gap;
      return turned(
         mirrored(
            {{bore, high - edge},
             {bore + edge, high},
             {inner, high},
             {inner, slot},
             {slit, slot},
             {slit, plate},
             {outer, plate},
             {outer + 0.05f * gap, high},
             {outside - edge, high},
             {outside, high - edge}},
            high
         ),
         segments
      );
   }
   const float ball = 0.3f * gap;
   const float groove = 1.04f * ball;
   const float last = std::acos(0.17f * gap / groove);
   constexpr int steps = 3;
   // the balls run in a groove of both rings; side is +1 for the outer ring, whose groove runs from the top down
   const auto addGroove = [&](Outline& outline, float side)
   {
      for (int i = -steps; i <= steps; ++i)
      {
         const auto point = groove * onCircle(-last * static_cast<float>(i) / static_cast<float>(steps));
         outline.emplace_back(middle + side * point.x, high + side * point.y);
      }
   };
   Outline outer_ring{
      {outer, 0.f}, {outside - edge, 0.f}, {outside, edge}, {outside, size.z - edge}, {outside - edge, size.z}, {outer, size.z}
   };
   addGroove(outer_ring, 1.f);
   Outline inner_ring{{bore + edge, 0.f}, {inner, 0.f}};
   addGroove(inner_ring, -1.f);
   inner_ring.insert(inner_ring.end(), {{inner, size.z}, {bore + edge, size.z}, {bore, size.z - edge}, {bore, edge}});
   PartBuilder builder(segments);
   builder.loop(outer_ring);
   builder.loop(inner_ring);
   const int balls = static_cast<int>(std::floor(tau * middle / (2.9f * ball)));
   for (int i = 0; i < balls; ++i)
   {
      const auto centre = middle * onCircle(tau * static_cast<float>(i) / static_cast<float>(balls));
      builder.append(ballMesh({centre, high}, ball, std::clamp(segments / 16, 2, 6)));
   }
   return builder.take();
}

std::optional<PolygonMesh> bushingMesh(const Values& values, int wanted)
{
   const float bore = 0.5f * values[0];
   const float length = values[2];
   const float sleeve = std::max(0.5f * values[1], 1.1f * bore);
   const float flange = std::max(0.5f * values[3], sleeve + 0.1f * values[4]);
   const float low = std::min(values[4], 0.8f * length);
   const float edge = std::min(0.2f * (sleeve - bore), 0.2f * low);
   return turned(
      {{bore + edge, 0.f},
       {flange - 0.5f * edge, 0.f},
       {flange, 0.5f * edge},
       {flange, low - 0.5f * edge},
       {flange - 0.5f * edge, low},
       {sleeve, low},
       {sleeve, std::max(length - 2.f * edge, low)},
       {sleeve - edge, length},
       {bore + edge, length},
       {bore, length - edge},
       {bore, edge}},
      roundedTo(wanted, 8)
   );
}

std::optional<PolygonMesh> springMesh(const Values& values, int wanted)
{
   constexpr int around = 8;
   const float wire = 0.5f * std::min(values[1], 0.45f * values[0]);
   const float coil = 0.5f * values[0] - wire;
   const float count = std::max(std::floor(values[3] + 0.5f), 1.f);
   const float closed = 2.f * wire * 1.02f;
   const float pitch = std::max((values[2] - 2.f * wire - 2.f * closed) / count, closed);
   const int per_turn = roundedTo(wanted, 8);
   const int sections = per_turn * (static_cast<int>(count) + 2);
   PartBuilder builder(around);
   // a circle across the wire after `turn` turns, moved along the wire by `ahead`
   const auto section = [&](float turn, float radius, float ahead)
   {
      const float active = glm::clamp(turn - 1.f, 0.f, count);
      const float height = wire + pitch * active + closed * (turn - active);
      const bool ends = (turn < 1.f) || (turn > count + 1.f);
      const bool change = (turn == 1.f) || (turn == count + 1.f);
      const float rise = change ? 0.5f * (closed + pitch) : (ends ? closed : pitch);
      const auto out = onCircle(tau * turn);
      const auto along = glm::normalize(glm::vec3(-out.y * tau * coil, out.x * tau * coil, rise));
      const glm::vec3 outward(out, 0.f);
      const auto up = glm::cross(outward, along);
      const auto centre = glm::vec3(coil * out, height) + ahead * along;
      return builder.placedRing(
         [&](int i)
         {
            const auto corner = radius * onCircle(tau * (static_cast<float>(i) + 0.5f) / static_cast<float>(around));
            return centre + corner.x * outward - corner.y * up;
         }
      );
   };
   const float all = count + 2.f;
   const float half = wire * std::numbers::sqrt2_v<float> / 2.f;
   const auto close = [&](const Ring& rim, float turn, float ahead)
   {
      const auto first = builder.positions().size();
      builder.gridCap(rim, 2, ahead < 0.f);
      const auto tip = section(turn, 0.f, ahead);
      builder.positions()[first] = builder.positions()[tip.front()];
      builder.positions().resize(first + 1);
   };
   const auto begin = section(0.f, half, -half);
   close(begin, 0.f, -wire);
   builder.start(begin);
   for (int i = 0; i <= sections; ++i)
   {
      builder.to(section(all * static_cast<float>(i) / static_cast<float>(sections), wire, 0.f));
   }
   builder.to(section(all, half, half));
   close(builder.last(), all, wire);
   return builder.take();
}

/// \brief true for the settings that open the disc or cut its edges, which the plain ladder of quads does not have.
bool hasSpokesOrBevel(const Values& values)
{
   constexpr size_t spokes = 5;
   constexpr size_t bevel = 9;
   return (values.size() > bevel) && ((values[spokes] >= 0.5f) || (values[bevel] > 0.f));
}

std::optional<PolygonMesh> gearMesh(const Values& values, int)
{
   const int teeth = std::max(static_cast<int>(std::floor(values[0] + 0.5f)), 3);
   const float module = values[1];
   const float thickness = values[2];
   const float bore = 0.5f * values[3];
   const float middle = 0.5f * module * static_cast<float>(teeth);
   const float outer = middle + module;
   const float root = middle - 1.25f * module;
   const float base = 0.9396926f * middle;
   const float sector = tau / static_cast<float>(teeth);
   const float backlash = values[4];
   constexpr int fewest_without_undercut = 18;
   const auto halfTooth = [&](float radius)
   {
      const float tangent = std::sqrt(std::max(radius * radius - base * base, 0.f)) / base;
      const float flank = 0.25f * sector + 0.0149044f - (tangent - std::atan(tangent)) - 0.25f * backlash / middle;
      if (teeth >= fewest_without_undercut)
      {
         return flank;
      }
      // the undercut of the gear's own code
      const float depth = middle - module;
      const float reach = std::sqrt(std::max(radius * radius - depth * depth, 0.f));
      return std::min(flank, 0.5f * sector - (0.4214279f * module - reach) / middle - std::atan2(reach, depth));
   };
   if (hasSpokesOrBevel(values) || (bore <= 0.f) || (root - bore < 0.2f * module) || (halfTooth(outer) <= 0.f))
   {
      return std::nullopt;
   }
   const float foot = std::max(base, glm::mix(root, outer, 0.25f));
   const std::array<float, 4> radii{root, foot, 0.5f * (foot + outer), outer};
   // each tooth is a ladder of quads that stands on the rim of a plain disc: `across` quads on a tooth and on a gap
   constexpr int fewest_round_the_bore = 48;
   const int across = std::max(1, (fewest_round_the_bore + 2 * teeth - 1) / (2 * teeth));
   PartBuilder builder(2 * across * teeth);
   const auto round = [&](float radius, float z)
   {
      return builder.placedRing(
         [&](int i)
         {
            const float place = (static_cast<float>(i) - 0.5f * static_cast<float>(across)) / static_cast<float>(2 * across);
            return glm::vec3(radius * onCircle(sector * place), z);
         }
      );
   };
   const auto rootRing = [&](float z)
   {
      return builder.placedRing(
         [&](int i)
         {
            const int place = i % (2 * across);
            const float half = halfTooth(root);
            const bool gap = place > across;
            const float share = static_cast<float>(gap ? place - across : place) / static_cast<float>(across);
            const float angle = gap ? glm::mix(half, sector - half, share) : glm::mix(-half, half, share);
            return glm::vec3(root * onCircle(sector * static_cast<float>(i / (2 * across)) + angle), z);
         }
      );
   };
   const float inner = root - std::min(0.7f * module, 0.5f * (root - bore));
   const auto lower = rootRing(0.f);
   const auto upper = rootRing(thickness);
   const auto first = round(bore, 0.f);
   builder.start(first);
   builder.to(round(inner, 0.f));
   builder.to(lower);
   builder.start(upper);
   builder.to(round(inner, thickness));
   builder.to(round(bore, thickness));
   builder.to(first);
   const auto columns = static_cast<size_t>(across);
   for (int tooth = 0; tooth < teeth; ++tooth)
   {
      const auto start = static_cast<size_t>(tooth) * 2 * columns;
      std::array<std::vector<Ring>, 2> sides;  // the rows of the lower and the upper face, from the root to the tip
      for (const bool top : {false, true})
      {
         const auto& ring = top ? upper : lower;
         auto& rows = sides[top ? 1 : 0];
         rows.emplace_back(
            ring.begin() + static_cast<std::ptrdiff_t>(start), ring.begin() + static_cast<std::ptrdiff_t>(start + columns + 1)
         );
         for (size_t row = 1; row < radii.size(); ++row)
         {
            auto& next = rows.emplace_back();
            const float half = halfTooth(radii[row]);
            for (int i = 0; i <= across; ++i)
            {
               const float angle = glm::mix(-half, half, static_cast<float>(i) / static_cast<float>(across));
               next.push_back(builder.add({radii[row] * onCircle(sector * static_cast<float>(tooth) + angle), top ? thickness : 0.f}));
            }
            const auto& last = rows[row - 1];
            for (size_t i = 0; i < columns; ++i)
            {
               builder.face(last[i], next[i], next[i + 1], last[i + 1], !top);
            }
         }
      }
      for (size_t row = 0; row + 1 < radii.size(); ++row)
      {
         builder.face(sides[0][row][0], sides[0][row + 1][0], sides[1][row + 1][0], sides[1][row][0], false);
         builder.face(sides[0][row + 1][columns], sides[0][row][columns], sides[1][row][columns], sides[1][row + 1][columns], false);
      }
      for (size_t i = 0; i < columns; ++i)
      {
         builder.face(sides[0].back()[i], sides[0].back()[i + 1], sides[1].back()[i + 1], sides[1].back()[i], false);
         const size_t gap = start + columns + i;
         const size_t next = (gap + 1) % lower.size();
         builder.face(lower[gap], lower[next], upper[next], upper[gap], false);
      }
   }
   return builder.take();
}

int knobRidges(float ridges)
{
   return 3 * static_cast<int>(std::floor(ridges / 3.f + 0.5f));
}

std::optional<PolygonMesh> knurledKnobMesh(const Values& values, int)
{
   const float outer = 0.5f * values[0];
   const float height = values[1];
   const int count = knobRidges(values[2]);
   const float spacing = outer / static_cast<float>(count);
   const float deepest = std::min(2.f * spacing, 0.08f * outer);
   const float depth = ownSize(values[4], std::min(1.2f * spacing, 0.06f * outer), 0.005f * outer, deepest);
   const float core = outer - 1.6f * depth;
   const float low = 0.16f * height;
   const float high = 0.94f * height;
   const float edge = 0.04f * outer;
   // only the grip needs four vertices per ridge, the rest has a third of them
   const int coarse = 4 * count / 3;
   const int across = coarse / 4;
   PartBuilder builder(coarse);
   const float bore = std::min(0.5f * values[3], 0.65f * outer);
   const auto begin = (bore > 0.f) ? builder.ring(bore, 0.7f * height) : builder.ring(outer - edge, 0.f);
   builder.roundGridCap(begin, across, true);
   builder.start(begin);
   if (bore > 0.f)
   {
      builder.along({{bore, edge}, {bore + edge, 0.f}, {outer - edge, 0.f}});
   }
   builder.along({{outer, edge}, {outer, low - edge}});
   builder.setSegments(4 * count);
   builder.changeTo(builder.ring(core, low));
   builder.knurl({outer, depth, count}, core, low, high, 0.f, 0.f, 1);
   builder.setSegments(coarse);
   builder.changeTo(builder.ring(core - 2.f * edge, height));
   builder.along({{0.76f * outer, height}, {0.7f * outer, height - 0.05f * outer}});
   builder.roundGridCap(builder.last(), across, false);
   return builder.take();
}

std::optional<PolygonMesh> pointerKnobMesh(const Values& values, int wanted)
{
   const float outer = 0.5f * values[0];
   const float height = values[1];
   const float edge = 0.045f * outer;
   const float foot = ownSize(values[3], 0.24f * height, std::min(0.24f * height, std::max(0.05f * height, 2.3f * edge)), 0.6f * height);
   const float large = 0.5f * ownSize(values[4], 0.84f * outer, 0.3f * outer, 1.08f * outer);
   const float small = 0.5f * ownSize(values[5], 0.24f * outer, 0.2f * outer, std::min(0.7f * outer, 2.f * large));
   const float reach = 1.12f * outer - small;  // between the middles of the grip's round ends
   const float lean = std::min(0.05f, 0.045f * outer / (height - foot));
   const int segments = std::max(roundedTo(wanted, 24), 48);
   const int front = segments / 6;      // quads round the pointed end
   const int back = 5 * segments / 12;  // quads round the wide end
   const int side = 5 * segments / 24;
   const float contact = std::acos((large - small) / reach);  // where the straight sides touch both circles, seen from the front
   PartBuilder builder(segments);
   // the drop shape of the grip, `inset` inside its outline; the first vertex is where the pointed end begins
   const auto drop = [&](float inset, float z)
   {
      return builder.placedRing(
         [&](int i)
         {
            const auto place = [&](float along, float radius, float angle)
            {
               const auto point = glm::vec2(along, 0.f) + (radius - inset) * onCircle(angle);
               return glm::vec3(point.y, 0.3f * outer - point.x, z);
            };
            const auto share = [](int part, int whole) { return static_cast<float>(part) / static_cast<float>(whole); };
            if (i <= front)
            {
               return place(reach, small, glm::mix(-contact, contact, share(i, front)));
            }
            if (i <= front + side)
            {
               return glm::mix(place(reach, small, contact), place(0.f, large, contact), share(i - front, side));
            }
            if (i <= front + side + back)
            {
               return place(0.f, large, glm::mix(contact, tau - contact, share(i - front - side, back)));
            }
            return glm::mix(place(0.f, large, -contact), place(reach, small, -contact), share(i - front - side - back, side));
         }
      );
   };
   // the foot's rings are turned so their vertices lie outside those of the grip
   const auto ring = [&](float radius, float z)
   {
      const float turn = -0.25f * tau - 0.5f * tau * static_cast<float>(front) / static_cast<float>(segments);
      return builder.placedRing(
         [&](int i) { return glm::vec3(radius * onCircle(turn + tau * static_cast<float>(i) / static_cast<float>(segments)), z); }
      );
   };
   const float beside = large - 0.3f * outer * (large - small) / reach;
   const float bore = std::min({0.5f * values[2], 0.25f * outer, beside - 0.07f * outer});
   if (bore > 0.f)
   {
      const auto end = ring(bore, 0.7f * height);
      builder.roundCap(end, bore, true);
      builder.start(end);
      builder.to(ring(bore, 0.5f * edge));
      builder.to(ring(bore + 0.5f * edge, 0.f));
      builder.to(ring(outer - edge, 0.f));
   }
   else
   {
      const auto rim = ring(outer - edge, 0.f);
      builder.roundCap(rim, outer - edge, true);
      builder.start(rim);
   }
   builder.to(ring(outer, edge));
   builder.to(ring(outer, 0.45f * foot));
   builder.to(ring(0.86f * outer, foot));
   builder.to(drop(0.f, foot));
   builder.to(drop(lean * (height - edge - foot), height - edge));
   builder.to(drop(lean * (height - foot) + edge, height));
   builder.gridCap(builder.last(), front, false);
   return builder.take();
}

constexpr std::array<glm::vec3, 4> button_holes{{{6.f, 0.f, 0.f}, {8.f, 0.f, 0.f}, {9.5f, 0.f, 0.f}, {11.f, 0.f, 0.f}}};

/// \brief half the bezel's width.
float buttonRadius(const Values& values)
{
   const float hole = chosen(button_holes, values[0]).x;
   return 0.5f * ownSize(values[4], 2.34f * hole, 2.1f * hole, 5.f * hole);
}

/// \param rim height of the bezel
/// \param mushroom_width width of the mushroom the user set, or 0
PolygonMesh buttonCap(float hole, float cap, float rim, float mushroom_width, int segments)
{
   const float edge = 0.05f * hole;
   const float stem = 0.75f * hole;
   PartBuilder builder(segments);
   const auto end = builder.ring(stem, -0.1f * hole);
   builder.roundCap(end, stem, true);
   builder.start(end);
   if (cap < 0.5f)
   {
      const float top = rim + 2.f * edge;
      builder.along({{stem, rim + edge}, {stem - edge, top}, {0.62f * hole, top}, {0.56f * hole, rim + edge}});
      builder.roundCap(builder.last(), 0.56f * hole, false);
      return builder.take();
   }
   const bool mushroom = cap > 1.5f;
   const float wide = mushroom ? 0.5f * ownSize(mushroom_width, 2.9f * hole, 1.7f * hole, 8.f * hole) : stem;
   const float low = mushroom ? std::max(0.95f * hole, rim + 0.1f * hole) : rim;
   const float shoulder = mushroom ? low + 0.22f * hole : low;
   const float ball = mushroom ? 1.5f * wide : 1.1f * stem;
   const float middle = shoulder - std::sqrt(ball * ball - wide * wide);
   builder.along({{stem, low}, {wide, low}, {wide, shoulder}});
   closeWithDome(builder, wide, ball, middle);
   return builder.take();
}

std::optional<PolygonMesh> buttonMesh(const Values& values, int wanted)
{
   const int segments = roundedTo(wanted, 12);
   const float hole = chosen(button_holes, values[0]).x;
   const float piece = values[2];
   const float rim = ownSize(values[5], 0.3f * hole, 0.2f * hole, 2.f * hole);
   if (piece > 1.5f)
   {
      return buttonCap(hole, values[1], rim, values[6], segments);
   }
   const float bezel = buttonRadius(values);
   const float open = 0.8f * hole;
   const float edge = 0.05f * hole;
   const float back = -ownSize(values[7], 2.f * hole, std::min(2.f * hole, values[3] + 0.46f * hole), 20.f * hole);
   const float body = 0.96f * hole;
   PartBuilder builder(segments);
   const auto end = builder.ring(0.66f * hole, back - 0.35f * hole);
   builder.roundCap(end, 0.66f * hole, true);
   builder.start(end);
   builder.along(
      {{0.66f * hole, back},
       {body - edge, back},
       {body, back + edge},
       {body, 0.f},
       {bezel, 0.f},
       {bezel, rim - 3.f * edge},
       {bezel - 1.5f * edge, rim},
       {open + edge, rim},
       {open, rim - edge},
       {open, 0.f}}
   );
   builder.roundCap(builder.last(), open, false);
   const float front = -values[3];
   builder.append(plainNut(hole, 2.3f * hole, front - 0.36f * hole, front, segments));
   if (piece < 0.5f)
   {
      builder.append(buttonCap(hole, values[1], rim, values[6], segments));
   }
   return builder.take();
}

std::optional<PolygonMesh> toggleMesh(const Values& values, int wanted)
{
   constexpr int step = 20;  // the box has two quads along its short sides for every three along the long ones
   const int segments = roundedTo(wanted, step);
   const int across = segments / 5;
   const float hole = 0.5f * values[0];
   const float top = ownSize(values[5], 1.45f * hole, 0.85f * hole, 10.f * hole);
   const float edge = 0.08f * hole;
   const float back = -values[2];
   const float neck = 0.96f * hole;
   const auto half = 0.5f * glm::vec3(
                               ownSize(values[6], 2.7f * hole, 2.1f * hole, 40.f * hole),
                               ownSize(values[7], 4.3f * hole, 2.1f * hole, 40.f * hole),
                               ownSize(values[8], 3.2f * hole, 1.1f * hole, 40.f * hole)
                            );
   const float tags = std::min(1.35f * hole, half.y - 0.3f * hole);  // distance between the solder tags
   PartBuilder builder(segments);
   const auto angleOf = [&](int i) { return tau * (0.15f + static_cast<float>(i) / static_cast<float>(segments)); };
   const auto box = [&](float z)
   {
      return builder.placedRing(
         [&](int i)
         {
            // one side after the other, from the middle of one rounded corner to the next
            const float radius = 0.15f * hole;
            const auto inner = glm::vec2(half) - radius;
            const std::array<glm::vec2, 4> corners{{{inner.x, inner.y}, {-inner.x, inner.y}, {-inner.x, -inner.y}, {inner.x, -inner.y}}};
            const int half_way = segments / 2;
            const int along = i % half_way;
            const bool is_long = along >= across;
            const int side = 2 * (i / half_way) + (is_long ? 1 : 0);
            const int place = is_long ? along - across : along;
            const int count = is_long ? half_way - across : across;
            const auto& from = corners[static_cast<size_t>(side)];
            const auto& next = corners[static_cast<size_t>((side + 1) % 4)];
            const float facing = tau * 0.25f * static_cast<float>(side + 1);
            if (place == 0)
            {
               return glm::vec3(from + radius * onCircle(facing - tau / 8.f), z);
            }
            const float share = static_cast<float>(place - 1) / static_cast<float>(count - 2);
            return glm::vec3(glm::mix(from, next, share) + radius * onCircle(facing), z);
         }
      );
   };
   const auto ring = [&](float radius, float z)
   { return builder.placedRing([&](int i) { return glm::vec3(radius * onCircle(angleOf(i)), z); }); };
   builder.start(box(back - 2.f * half.z));
   builder.gridCap(builder.last(), across, true);
   builder.to(box(back));
   builder.to(ring(neck, back));
   builder.to(ring(neck, top - 2.f * edge));
   builder.to(ring(neck - 2.f * edge, top));

   // the lever, a round cone in its own space: it turns about a point half a radius below the top
   const float small = 0.34f * hole;
   const float large = 0.5f * ownSize(values[4], 1.04f * hole, 0.3f * hole, 1.6f * hole);
   const float least = large + 0.7f * hole + 3.f * std::max(large - small, 0.f);
   const float length = ownSize(values[3], 3.62f * hole, least, 40.f * hole) + 0.5f * hole - large;
   const float sine = (small - large) / length;
   const float cosine = std::sqrt(1.f - sine * sine);
   const float tilt = glm::radians(values[1]);
   const auto first = builder.positions().size();
   const glm::vec2 low(small * cosine, small * sine);
   const glm::vec2 high(large * cosine, length + large * sine);
   const auto foot = builder.placedRing(
      [&](int i)
      {
         // where the cone leaves the flat top
         const auto out = onCircle(angleOf(i));
         const float tip = out.y * std::sin(tilt);
         const float start = low.x * tip + low.y * std::cos(tilt);
         const float rise = (high.x - low.x) * tip + (high.y - low.y) * std::cos(tilt);
         const auto point = glm::mix(low, high, (0.5f * hole - start) / rise);
         return glm::vec3(point.x * out, point.y);
      }
   );
   builder.to(foot);
   const float begin = std::asin(sine);
   constexpr int steps = 4;
   for (int i = 0; i <= steps; ++i)
   {
      const auto point = large * onCircle(glm::mix(begin, 0.15f * tau, static_cast<float>(i) / static_cast<float>(steps)));
      builder.to(ring(point.x, length + point.y));
   }
   const auto inside = builder.positions().size();
   builder.roundGridCap(builder.last(), across, false);
   auto& positions = builder.positions();
   for (size_t i = inside; i < positions.size(); ++i)
   {
      positions[i].z = length + std::sqrt(large * large - glm::dot(glm::vec2(positions[i]), glm::vec2(positions[i])));
   }
   for (size_t i = first; i < positions.size(); ++i)
   {
      const auto local = positions[i];
      positions[i] = {
         local.x,
         local.y * std::cos(tilt) - local.z * std::sin(tilt),
         local.y * std::sin(tilt) + local.z * std::cos(tilt) + top - 0.5f * hole
      };
   }
   builder.append(plainNut(hole, 2.67f * hole, 0.f, 0.62f * hole, roundedTo(wanted, 12)));
   for (const float y : {-tags, 0.f, tags})
   {
      builder.append(boxMesh({0.f, y, back - 2.f * half.z - 0.5f * hole}, {0.4f * hole, 0.12f * hole, 0.8f * hole}));
   }
   return builder.take();
}

struct MachineKind
{
   std::string_view type_id;
   size_t parameters;
   float (*radius)(const Values&);
   std::optional<PolygonMesh> (*mesh)(const Values&, int);
};

float halfOfFirst(const Values& values)
{
   return 0.5f * values[0];
}

/// \brief the radius of the screw holes in a sheet, whose size is the parameter with this number.
template <size_t Place>
float screwHole(const Values& values)
{
   return clearanceRadius(values[Place]);
}

constexpr std::array<MachineKind, 31> kinds{{
   {"ball_bearing", 5, [](const Values& values) { return 0.5f * bearingSize(values).y; }, bearingMesh},
   {"flange_bushing", 5, [](const Values& values) { return 0.5f * std::max(values[1], values[3]); }, bushingMesh},
   {"compression_spring", 4, halfOfFirst, springMesh},
   {"spur_gear", 5, [](const Values& values) { return values[1] * (0.5f * values[0] + 1.f); }, gearMesh},
   {"knurled_knob", 5, halfOfFirst, knurledKnobMesh},
   {"pointer_knob", 6, halfOfFirst, pointerKnobMesh},
   {"push_button", 8, buttonRadius, buttonMesh},
   {"toggle_switch", 9, halfOfFirst, toggleMesh},
   {"mounting_plate", 9, screwHole<7>, mountingPlateMesh},
   {"l_bracket", 6, screwHole<5>, angleBracketMesh},
   {"u_bracket", 7, screwHole<6>, channelBracketMesh},
   {"pipe_clamp", 4, screwHole<3>, pipeClampMesh},
   {"hinge", 9, screwHole<6>, hingeMesh},
   {"pull_handle", 5, [](const Values& values) { return 0.5f * values[2]; }, pullHandleMesh},
   {"slot_profile", 5, [](const Values& values) { return 10.f + 5.f * values[0]; }, slotProfileMesh},
   {"i_beam", 6, [](const Values& values) { return values[4]; }, beamMesh},
   {"pipe_elbow", 5, halfOfFirst, pipeElbowMesh},
   {"pipe_tee", 6, halfOfFirst, pipeTeeMesh},
   {"pipe_flange", 7, screwHole<6>, pipeFlangeMesh},
   {"raised_panel", 6, [](const Values& values) { return std::min(values[3], 0.5f * std::min(values[0], values[1])); }, raisedPanelMesh},
   {"vent_plate", 8, screwHole<7>, ventPlateMesh},
   {"access_hatch", 6, [](const Values& values) { return values[4]; }, accessHatchMesh},
   {"rocker_switch", 7, [](const Values& values) { return 0.5f * values[1]; }, rockerSwitchMesh},
   {"indicator_lamp", 8, lampRadius, indicatorLampMesh},
   {"round_connector", 8, halfOfFirst, roundConnectorMesh},
   {"usb_c_port", 4, [](const Values&) { return 1.58f; }, usbPortMesh},
   {"cable_gland", 8, glandRadius, cableGlandMesh},
   {"heat_sink", 7, halfOfFirst, heatSinkMesh},
   {"cooling_fan", 8, fanRadius, coolingFanMesh},
   {"chain", 5, [](const Values& values) { return 0.5f * values[3]; }, chainMesh},
   {"rope", 6, [](const Values& values) { return 0.5f * values[1]; }, ropeMesh},
}};

const MachineKind* findKind(std::string_view type_id)
{
   const auto found = std::ranges::find(kinds, type_id, &MachineKind::type_id);
   return (found != kinds.end()) ? &*found : nullptr;
}

std::optional<Values> valuesOf(const SceneObject& part, const MachineKind& kind)
{
   if (part.shape.values.size() < kind.parameters)
   {
      return std::nullopt;
   }
   Values values;
   for (const auto& value : part.shape.values)
   {
      values.push_back(value.x);
   }
   return values;
}
}  // namespace

bool isMachinePart(std::string_view type_id)
{
   return (type_id == drawn_plate) || (findKind(type_id) != nullptr);
}

std::optional<float> machinePartRadius(const SceneObject& part)
{
   if (part.shape.type_id == drawn_plate)
   {
      return drawnPlateRadius(part.shape);
   }
   const auto* kind = findKind(part.shape.type_id);
   const auto values = (kind != nullptr) ? valuesOf(part, *kind) : std::nullopt;
   return values ? std::optional(kind->radius(*values)) : std::nullopt;
}

std::optional<PolygonMesh> machinePartMesh(const SceneObject& part, int segments)
{
   if (part.shape.type_id == drawn_plate)
   {
      return part.modifiers.empty() ? drawnPlateMesh(part.shape, segments) : std::nullopt;
   }
   const auto* kind = findKind(part.shape.type_id);
   const auto values = ((kind != nullptr) && part.modifiers.empty()) ? valuesOf(part, *kind) : std::nullopt;
   return values ? kind->mesh(*values, segments) : std::nullopt;
}
