#include "core/electricsmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <numbers>

#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/roundedbox.h"
#include "core/sectionmesh.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;

enum class Piece
{
   Whole,
   Housing,
   Inside
};

Piece pieceOf(float choice)
{
   return static_cast<Piece>(std::clamp(static_cast<int>(wholeNumber(choice)), 0, 2));
}

template <typename Size, size_t Count>
const Size& chosen(const std::array<Size, Count>& sizes, float choice)
{
   return sizes[static_cast<size_t>(std::clamp(static_cast<int>(wholeNumber(choice)), 0, static_cast<int>(Count) - 1))];
}

/// \brief the paddle of a rocker switch: a disc across the switch, cut flat at the bottom and with a shallow V on top.
struct Rocker
{
   float radius;
   float half_width;
   float bevel;
   int half_top;  //!< quads on half of the V
   int side;      //!< quads on each round end

   static constexpr float slope_sine = 0.2419219f;
   static constexpr float slope_cosine = 0.9702957f;

   Ring ring(PartBuilder& builder, float inset, float x) const
   {
      const float r = radius - inset;
      const float bottom = 0.4f * radius - inset;
      const float valley = 0.1f * radius - inset;
      const float low = std::asin(-bottom / r);
      const float high = std::asin(slope_sine) + std::asin(valley / r);
      const auto right = r * onCircle(low);
      const auto top = r * onCircle(high);
      const glm::vec2 middle(0.f, valley / slope_cosine);
      auto outline = lineOf({-right.x, right.y}, right, 2 * half_top);
      append(outline, arcOf({0.f, 0.f}, r, low, high, side));
      append(outline, lineOf(top, middle, half_top));
      append(outline, lineOf(middle, {-top.x, top.y}, half_top));
      append(outline, arcOf({0.f, 0.f}, r, 0.5f * tau - high, 0.5f * tau - low, side));
      outline.pop_back();
      return builder.placedRing(
         [&](int i)
         {
            const auto& point = outline[static_cast<size_t>(i)];
            return glm::vec3(x, point.x, point.y);
         }
      );
   }

   /// \brief takes a point of a mark (across the switch, along the face, above the face) to its place on the paddle.
   /// \param end +1 for the end at positive y, -1 for the other one
   glm::vec3 onFace(const glm::vec3& point, float end) const
   {
      const float level = 0.1f * radius + point.z;
      const float along = slope_cosine * point.y - slope_sine * level;
      return {end * point.x, end * along, slope_sine * point.y + slope_cosine * level};
   }

   PolygonMesh mesh(int segments) const
   {
      PartBuilder builder(4 * half_top + 2 * side);
      builder.start(ring(builder, bevel, -half_width));
      builder.gridCap(builder.last(), 2 * half_top, true);
      builder.to(ring(builder, 0.f, bevel - half_width));
      builder.to(ring(builder, 0.f, half_width - bevel));
      builder.to(ring(builder, bevel, half_width));
      builder.gridCap(builder.last(), 2 * half_top, false);

      // the marks for on and off, a line and a ring
      const float mark = std::min(radius, 1.5f * half_width);
      const float raised = 0.04f * mark;
      auto line = boxMesh({0.f, 0.f, 0.f}, {0.03f * mark, 0.15f * mark, raised});
      PartBuilder circle(segments);
      circle.loop({{0.1f * mark, -raised}, {0.15f * mark, -raised}, {0.15f * mark, raised}, {0.1f * mark, raised}});
      auto off = circle.take();
      const glm::vec3 place(0.f, 0.55f * radius, 0.f);
      std::ranges::for_each(line.positions, [&](glm::vec3& point) { point = onFace(point + place, 1.f); });
      std::ranges::for_each(off.positions, [&](glm::vec3& point) { point = onFace(point + place, -1.f); });
      builder.append(line);
      builder.append(off);
      return builder.take();
   }
};

constexpr std::array<float, 6> lamp_holes{3.f, 4.f, 5.f, 6.f, 8.f, 11.f};

/// \param height height of the lens the user set, or 0
PolygonMesh lampLens(float hole, float lens, float height, int segments)
{
   const float stem = 0.8f * hole;
   PartBuilder builder(segments);
   const auto end = builder.ring(stem, -0.1f * hole);
   builder.roundCap(end, stem, true);
   builder.start(end);
   if (lens > 1.5f)
   {
      const float edge = 0.07f * hole;
      const float top = ownSize(height, 0.62f * hole, 0.55f * hole, 20.f * hole);
      builder.along({{stem, top - edge}, {stem - edge, top}});
      builder.roundCap(builder.last(), stem - edge, false);
      return builder.take();
   }
   const bool tall = lens > 0.5f;
   const float ball = (tall ? 1.f : 0.84f) * hole;
   const float rise = ball - std::sqrt(ball * ball - stem * stem);  // height of the dome
   const float shoulder = ownSize(height, (tall ? 1.45f : 0.55f) * hole + rise, (tall ? 1.3f : 0.5f) * hole + rise, 20.f * hole) - rise;
   if (tall)
   {
      // three grooves that spread the light
      for (int i = 0; i < 3; ++i)
      {
         const float low = (0.6f + 0.26f * static_cast<float>(i)) * hole;
         builder.along({{stem, low}, {stem - 0.07f * hole, low + 0.08f * hole}, {stem, low + 0.16f * hole}});
      }
   }
   builder.along({{stem, shoulder}});
   closeWithDome(builder, stem, ball, shoulder + rise - ball);
   return builder.take();
}

struct GlandSize
{
   float diameter;
   float flats;
   float thread;  //!< length
   float cable;   //!< widest cable
};

constexpr std::array<GlandSize, 5> glands{
   {{12.f, 15.f, 8.f, 6.5f}, {16.f, 20.f, 10.f, 10.f}, {20.f, 24.f, 10.f, 12.f}, {25.f, 30.f, 11.f, 17.f}, {32.f, 38.f, 12.f, 22.f}}
};

/// \brief the chosen gland with the sizes the user set instead.
GlandSize glandSize(const PartValues& values)
{
   auto size = chosen(glands, values[0]);
   const float bore = 0.5f * size.cable + 0.3f;
   size.flats = ownSize(values[6], size.flats, std::max(1.16f * size.diameter, bore / 0.32f), 3.f * size.diameter);
   size.thread = ownSize(values[7], size.thread, 7.f, 100.f);  // room for three turns
   return size;
}
}  // namespace

std::optional<PolygonMesh> rockerSwitchMesh(const PartValues& values, int wanted)
{
   const auto hole = 0.5f * glm::vec2(values[0], values[1]);
   const float least = std::min(hole.x, hole.y);
   const float border = ownSize(values[4], 0.16f * least, 0.08f * least, least);
   const float rim = ownSize(values[5], 0.22f * least, 0.1f * least, least);
   const float edge = 0.05f * least;
   const auto open = hole - 0.14f * least;
   const float turn = 0.94f * open.y;
   const float pivot = rim - 0.08f * turn;
   const float floor = pivot - 0.66f * turn;
   const float back = -ownSize(values[6], 0.25f * turn - floor, std::max(0.05f * least - floor, 0.1f * least), 300.f);
   const auto piece = pieceOf(values[3]);
   const int fine = std::clamp(wanted / 24, 1, 4);
   PartBuilder builder(4);
   if (piece != Piece::Inside)
   {
      const auto straight = glm::max(glm::ivec2(glm::round(2.f * hole / (0.5f * least))), 1);
      const RoundedBox bezel{hole + border, 0.15f * least + border, fine, straight};
      const RoundedBox well{open, 0.1f * least, fine, straight};
      builder.setSegments(bezel.segments());
      builder.start(bezel.ring(builder, border + edge, back));
      bezel.cap(builder, builder.last(), border + edge, back, true);
      for (const auto& point : std::array<glm::vec2, 5>{{{border, back + edge}, {border, 0.f}, {0.f, 0.f}, {0.f, rim - edge}, {edge, rim}}})
      {
         builder.to(bezel.ring(builder, point.x, point.y));
      }
      builder.to(well.ring(builder, 0.f, rim));
      builder.to(well.ring(builder, 0.f, floor));
      well.cap(builder, builder.last(), 0.f, floor, false);
      for (const float side : {-1.f, 0.f, 1.f})
      {
         builder.append(boxMesh({0.f, side * 0.6f * hole.y, back - 0.35f * least}, {0.32f * least, 0.06f * least, 0.4f * least}));
      }
   }
   if (piece != Piece::Housing)
   {
      const Rocker rocker{turn, open.x - 0.04f * least, 0.06f * least, fine, std::max(fine, 2)};
      auto paddle = rocker.mesh(12 * std::clamp(wanted / 24, 1, 3));
      const float tilt = glm::radians(values[2]);
      for (auto& point : paddle.positions)
      {
         point = {
            point.x, point.y * std::cos(tilt) + point.z * std::sin(tilt), pivot + point.z * std::cos(tilt) - point.y * std::sin(tilt)
         };
      }
      builder.append(paddle);
   }
   return builder.take();
}

float lampRadius(const PartValues& values)
{
   const float hole = chosen(lamp_holes, values[0]);
   return 0.5f * ownSize(values[4], 2.7f * hole, 2.2f * hole, 6.f * hole);
}

std::optional<PolygonMesh> indicatorLampMesh(const PartValues& values, int wanted)
{
   const int segments = roundedTo(wanted, 12);
   const float hole = chosen(lamp_holes, values[0]);
   const auto piece = pieceOf(values[2]);
   if (piece == Piece::Inside)
   {
      return lampLens(hole, values[1], values[5], segments);
   }
   const float body = 0.96f * hole;
   const float edge = 0.06f * hole;
   const float bezel = lampRadius(values);
   const float back = -ownSize(values[6], 2.2f * hole, std::min(2.2f * hole, values[3] + 0.5f * hole), 20.f * hole);
   const float end = back - 0.3f * hole;
   PartBuilder builder(segments);
   const auto first = builder.ring(0.7f * hole, end);
   builder.roundCap(first, 0.7f * hole, true);
   builder.start(first);
   builder.along(
      {{0.7f * hole, back},
       {body - edge, back},
       {body, back + edge},
       {body, 0.f},
       {bezel, 0.f},
       {bezel, 0.14f * hole},
       {1.02f * hole, 0.48f * hole},
       {0.9f * hole, 0.48f * hole},
       {0.84f * hole, 0.42f * hole},
       {0.84f * hole, 0.1f * hole}}
   );
   builder.roundCap(builder.last(), 0.84f * hole, false);
   const float front = -values[3];
   builder.append(plainNut(hole, 2.3f * hole, front - 0.4f * hole, front, segments));
   const float lead = 0.11f * hole;
   const float lead_length = ownSize(values[7], 1.1f * hole, 0.1f * hole, 40.f * hole);
   for (const float side : {-0.36f, 0.36f})
   {
      builder.append(roundBody(
         {{lead, end - lead_length}, {lead, end + 0.1f * hole}},
         12,
         [&](const glm::vec3& point) { return point + glm::vec3(side * hole, 0.f, 0.f); }
      ));
   }
   if (piece == Piece::Whole)
   {
      builder.append(lampLens(hole, values[1], values[5], segments));
   }
   return builder.take();
}

std::optional<PolygonMesh> roundConnectorMesh(const PartValues& values, int wanted)
{
   const int segments = roundedTo(wanted, 24);
   const float shell = 0.5f * values[0];
   const int count = static_cast<int>(wholeNumber(values[1]));
   const bool sockets = values[2] > 0.5f;
   const auto piece = pieceOf(values[4]);
   const float hole = std::min(clearanceRadius(values[3]), 0.35f * shell);
   const float half = std::max(0.7071068f * (shell + hole) + 2.f * hole + 0.06f * shell, 1.15f * shell);
   const float flange = 0.16f * shell;
   const float face = 0.42f * shell;  // front of the insert
   const float front = ownSize(values[5], 1.25f * shell, shell, 20.f * shell);
   const float back = -0.8f * shell;
   const float body = 0.88f * shell;
   const float edge = 0.05f * shell;
   const float inside = 0.8f * shell;
   PartBuilder builder(segments);
   if (piece != Piece::Inside)
   {
      const auto end = builder.ring(body - edge, back);
      builder.roundCap(end, body - edge, true);
      builder.start(end);
      builder.along({{body, back + edge}, {body, flange}, {shell, flange}});
      constexpr int ridges = 4;
      const float pitch = (front - 0.1f * shell - face) / static_cast<float>(ridges);
      for (int i = 0; i < ridges; ++i)
      {
         const float low = face + pitch * static_cast<float>(i);
         builder.along(
            {{shell, low}, {0.93f * shell, low + 0.25f * pitch}, {0.93f * shell, low + 0.5f * pitch}, {shell, low + 0.75f * pitch}}
         );
      }
      builder.along({{shell, front - edge}, {shell - edge, front}, {inside + edge, front}, {inside, front - edge}, {inside, flange}});
      builder.roundCap(builder.last(), inside, false);
      const HoledSquare plate{half, hole, 0.92f * shell, hole, half - 1.5f * hole};
      builder.append(plate.section(segments / 8).extruded(flange, 1));
      builder.append(boxMesh(
         {0.f, inside - 0.03f * shell, 0.5f * (flange + front - 0.1f * shell)},
         {0.08f * shell, 0.05f * shell, 0.5f * (front - 0.1f * shell - flange)}
      ));
   }
   if (piece != Piece::Housing)
   {
      const float insert = 0.78f * shell;
      builder.append(
         roundBody({{insert, flange}, {insert, face - edge}, {insert - edge, face}}, segments, [](const glm::vec3& point) { return point; })
      );
      const bool centre = (count == 1) || (count > 5);
      const int round = centre ? count - 1 : count;
      const float circle = 0.5f * shell;
      const float spacing = (round > 1) ? 2.f * circle * std::sin(0.5f * tau / static_cast<float>(round)) : shell;
      const float widest = 2.f * std::min(0.14f * shell, 0.28f * spacing);
      const float pin = 0.5f * ownSize(values[6], 2.f * std::min(0.11f * shell, 0.24f * spacing), 0.04f * shell, widest);
      const float end = back - ownSize(values[7], 0.4f * shell, 0.05f * shell, 20.f * shell);
      const int around = 12 * std::clamp(wanted / 48, 1, 2);
      for (int i = 0; i < count; ++i)
      {
         const float angle = tau * (0.25f + (static_cast<float>(i) + 0.5f) / static_cast<float>(std::max(round, 1)));
         const auto middle = (i < round) ? circle * onCircle(angle) : glm::vec2(0.f);
         const auto place = [&](const glm::vec3& point) { return point + glm::vec3(middle, 0.f); };
         const float top = sockets ? 0.5f * (flange + face) : front - 0.3f * shell;
         const float tip = 0.4f * pin;
         builder.append(roundBody({{pin, end}, {pin, top - tip}, {pin - tip, top}}, around, place));
         if (sockets)
         {
            const float wall = 1.7f * pin;
            const float high = front - 0.4f * shell;
            builder.append(roundBody(
               {{wall, face - edge}, {wall, high - 0.3f * pin}, {wall - 0.3f * pin, high}, {pin, high}, {pin, face + edge}}, around, place
            ));
         }
      }
   }
   return builder.take();
}

std::optional<PolygonMesh> usbPortMesh(const PartValues& values, int wanted)
{
   const float back = -values[0];
   const bool legs = values[1] > 0.5f;
   const auto piece = pieceOf(values[2]);
   const float leg = 0.5f * (1.58f + ownSize(values[3], 1.42f, 0.1f, 20.f));  // the legs begin inside the shell's round side
   const int fine = std::clamp(wanted / 16, 2, 6);
   PartBuilder builder(4);
   if (piece != Piece::Inside)
   {
      const RoundedBox shell{{4.47f, 1.58f}, 1.58f, fine, {2 * fine, 0}};
      builder.setSegments(shell.segments());
      builder.start(shell.ring(builder, 0.f, back));
      shell.cap(builder, builder.last(), 0.f, back, true);
      for (const auto& point : std::array<glm::vec2, 5>{{{0.f, -0.08f}, {0.08f, 0.f}, {0.22f, 0.f}, {0.3f, -0.08f}, {0.3f, back + 0.9f}}})
      {
         builder.to(shell.ring(builder, point.x, point.y));
      }
      shell.cap(builder, builder.last(), 0.3f, back + 0.9f, false);
      for (const float side : {-4.47f, 4.47f})
      {
         for (const float z : {-1.6f, back + 1.2f})
         {
            if (legs)
            {
               builder.append(boxMesh({side, -leg, z}, {0.12f, leg, 0.5f}));
            }
         }
      }
   }
   if (piece != Piece::Housing)
   {
      const RoundedBox tongue{{3.345f, 0.35f}, 0.2f, 1, {2 * fine, 1}};
      const float front = -0.6f;
      builder.setSegments(tongue.segments());
      builder.start(tongue.ring(builder, 0.f, back + 0.8f));
      tongue.cap(builder, builder.last(), 0.f, back + 0.8f, true);
      builder.to(tongue.ring(builder, 0.f, front - 0.12f));
      builder.to(tongue.ring(builder, 0.12f, front));
      tongue.cap(builder, builder.last(), 0.12f, front, false);
      const float low = back + 1.f;
      constexpr float high = -1.1f;
      constexpr int contacts = 12;
      for (int i = 0; i < contacts; ++i)
      {
         const float x = 0.5f * (static_cast<float>(i) - 0.5f * static_cast<float>(contacts - 1));
         for (const float y : {-0.35f, 0.35f})
         {
            builder.append(boxMesh({x, y, 0.5f * (low + high)}, {0.13f, 0.04f, 0.5f * (high - low)}));
         }
      }
   }
   return builder.take();
}

float glandRadius(const PartValues& values)
{
   return 0.5f * glandSize(values).flats;
}

std::optional<PolygonMesh> cableGlandMesh(const PartValues& values, int wanted)
{
   constexpr float pitch = 1.5f;
   const auto size = glandSize(values);
   const int segments = std::max(roundedTo(wanted, 12), 24);
   const float flats = size.flats;
   const float rim = 0.475f * flats;
   const float bore = 0.5f * size.cable + 0.3f;
   const bool threaded = values[2] > 0.5f;
   const float major = 0.5f * size.diameter - values[3];
   const float radius = threaded ? major - 0.5412659f * pitch : major;
   const float tip = -size.thread;
   const float start = tip + 0.5f * pitch;
   const float base = 0.28f * flats;
   const float neck = 0.38f * flats;

   // the thread's ends need edges that are short against the pitch
   const int fewest = threaded ? 12 * static_cast<int>(std::ceil(tau * major / (12.f * 0.65f * pitch))) : 0;
   PartBuilder builder(std::max(segments, fewest));
   const auto mouth = builder.ring(bore, tip);
   builder.start(mouth);
   builder.along({{radius - 0.5f * pitch, tip}, {radius, start}});
   if (threaded)
   {
      const int turns = static_cast<int>(std::floor(size.thread / pitch - 1.6f));
      builder.thread({radius, major, pitch, start, turns}, false);
      builder.to(builder.ring(radius, start + pitch * static_cast<float>(turns + 1)));
   }
   builder.along({{radius, 0.f}, {rim, 0.f}});
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, base, 1.f));
   const float low = base + 0.05f * flats;  // where the cap nut begins
   builder.along({{rim, base}, {neck, base}, {neck, low + 0.2f * flats}, {bore, low + 0.2f * flats}});
   builder.to(mouth);

   const float high = low + 0.34f * flats;  // top of the cap nut's hexagon
   const float top = high + 0.3f * flats;
   const float dome = 0.44f * flats;
   const float open = bore + 0.02f * flats;
   const float bend = std::min(0.2f * flats, dome - open - 0.02f * flats);
   const float inside = 0.4f * flats;
   PartBuilder cap(segments);
   const auto entry = cap.ring(inside, low);
   cap.start(entry);
   cap.to(cap.ring(rim, low));
   cap.to(cap.chamferedHexagon(flats, rim, low, -1.f));
   cap.to(cap.chamferedHexagon(flats, rim, high, 1.f));
   cap.along({{rim, high}, {dome, high}, {dome, top - bend}});
   constexpr int steps = 4;
   for (int i = 1; i <= steps; ++i)
   {
      const auto point = bend * onCircle(0.25f * tau * static_cast<float>(i) / static_cast<float>(steps));
      cap.to(cap.ring(dome - bend + point.x, top - bend + point.y));
   }
   cap.along({{open, top}, {open, low + 0.3f * flats}, {inside, low + 0.3f * flats}});
   cap.to(entry);
   builder.append(cap.take());

   const float seal = bore + 0.01f * flats;
   const float cable = std::min(0.5f * values[1], seal - 0.06f * flats);
   const float lip = std::min(0.035f * flats, 0.3f * (seal - cable));
   PartBuilder rubber(segments);
   rubber.loop(
      {{cable, low + 0.32f * flats},
       {seal, low + 0.32f * flats},
       {seal, top + 0.01f * flats},
       {seal - lip, top + 0.01f * flats + lip},
       {cable + lip, top + 0.01f * flats + lip},
       {cable, top + 0.01f * flats}}
   );
   builder.append(rubber.take());
   if (values[5] > 0.5f)
   {
      const float front = -values[4];
      builder.append(plainNut(0.5f * size.diameter, 1.05f * flats, front - 0.18f * flats, front, segments));
   }
   return builder.take();
}
