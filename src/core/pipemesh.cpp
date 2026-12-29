#include "core/pipemesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>

#include "core/partbuilder.h"
#include "core/sheetmesh.h"

namespace
{
constexpr float pi = std::numbers::pi_v<float>;

/// \brief the measures the elbow and the tee share.
struct Pipe
{
   float outer;
   float inner;
   float collar;  //!< radius of the thicker ends
   float length;  //!< of a collar; 0: none
   float edge;

   Pipe(float diameter, float wall, float collar_length) : outer(0.5f * diameter), length(collar_length)
   {
      const float t = std::min(wall, 0.6f * outer);
      inner = outer - t;
      collar = (length > 0.f) ? outer + 0.8f * t : outer;
      edge = std::min(0.3f * t, 0.2f * length);
   }

   /// \brief the outline of an end from the pipe's outside to its inside; heights are measured from the end's rim, against
   /// the way the pipe points.
   std::vector<glm::vec2> end() const
   {
      if (length <= 0.f)
      {
         return {{outer, 0.f}, {inner, 0.f}};
      }
      return {
         {outer, length},
         {collar - edge, length},
         {collar, length - edge},
         {collar, edge},
         {collar - edge, 0.f},
         {inner, 0.f},
         {inner, length}
      };
   }
};

/// \brief the points round a square of `count` quads per side, counter-clockwise.
std::vector<glm::ivec2> squareOutline(int count)
{
   std::vector<glm::ivec2> points;
   for (int side = 0; side < 4; ++side)
   {
      for (int i = 0; i < count; ++i)
      {
         const std::array<glm::ivec2, 4> places{{{i, 0}, {count, i}, {count - i, count}, {0, count - i}}};
         points.push_back(places[static_cast<size_t>(side)]);
      }
   }
   return points;
}

/// \brief the direction from the middle of such a square to a point of its outline, evenly spread over a circle.
glm::vec2 squareDirection(glm::ivec2 point, int count)
{
   const auto share = 2.f * glm::vec2(point) / static_cast<float>(count) - 1.f;
   return glm::normalize(glm::tan(0.25f * pi * share));
}

/// \brief the lines round an axis that is divided into sectors with a block of quads in the middle of each.
struct Sectors
{
   int sectors;
   int block;         //!< quads across a block
   int gap;           //!< quads between two blocks
   float half_block;  //!< angle

   int perSector() const
   {
      return block + gap;
   }

   int count() const
   {
      return sectors * perSector();
   }

   /// \brief the angle of a line; the first line is the first side of the block round angle 0.
   float angle(int line) const
   {
      const float sector = 2.f * pi / static_cast<float>(sectors);
      const int place = line % perSector();
      const float start = sector * static_cast<float>(line / perSector()) - half_block;
      if (place <= block)
      {
         return start + 2.f * half_block * static_cast<float>(place) / static_cast<float>(block);
      }
      return start + 2.f * half_block + (sector - 2.f * half_block) * static_cast<float>(place - block) / static_cast<float>(gap);
   }

   bool inBlock(int column) const
   {
      return column % perSector() < block;
   }
};
}  // namespace

std::optional<PolygonMesh> pipeElbowMesh(const PartValues& values, int wanted)
{
   const Pipe pipe(values[0], values[1], values[4]);
   const float radius = std::max(values[2], 1.1f * pipe.collar);
   const float quarters = values[3] / 90.f;
   SheetPath path({0.f, 0.f}, {0.f, 1.f});
   path.straight(pipe.length).turn(-radius, quarters).straight(pipe.length);
   const float length = path.length();
   const auto& bend = path.bends().front();
   const int segments = roundedTo(wanted, 8);
   const int steps = std::max(2, static_cast<int>(std::lround(quarters * static_cast<float>(segments) / 4.f)));
   const auto bendRow = [&](int i) { return glm::mix(bend.from, bend.to, static_cast<float>(i) / static_cast<float>(steps)); };

   // built as a straight pipe along z, then laid along the path
   std::vector<glm::vec2> outline;
   const auto end = pipe.end();
   for (auto point = end.rbegin(); point != end.rend(); ++point)
   {
      outline.push_back(*point);
   }
   for (int i = 1; i < steps; ++i)
   {
      outline.emplace_back(pipe.outer, bendRow(i));
   }
   for (const auto& point : end)
   {
      outline.emplace_back(point.x, length - point.y);
   }
   for (int i = steps - 1; i > 0; --i)
   {
      outline.emplace_back(pipe.inner, bendRow(i));
   }
   PartBuilder builder(segments);
   builder.loop(outline);
   for (auto& point : builder.positions())
   {
      const auto side = path.at(point.z, -point.x);
      point = {side.x, point.y, side.y};
   }
   return builder.take();
}

std::optional<PolygonMesh> pipeTeeMesh(const PartValues& values, int wanted)
{
   const Pipe pipe(values[0], values[1], values[4]);
   const float least = 1.1f * pipe.collar + pipe.length;
   const float run = std::max(0.5f * values[2], least);
   const float branch = std::max(values[3], least);
   const bool cross = values[5] > 0.5f;
   const int segments = roundedTo(wanted, 8);
   const int half = segments / 2;
   PartBuilder builder(segments);

   // The pipes meet in half ellipses that all run from one side point to the other. Each arm starts on two of them.
   struct Curves
   {
      Ring upper_right;
      Ring upper_left;
      Ring lower_right;
      Ring lower_left;
   };
   const auto curvesAt = [&](float radius)
   {
      const auto first = builder.add({0.f, -radius, 0.f});
      const auto last = builder.add({0.f, radius, 0.f});
      const auto curve = [&](float x, float z)
      {
         Ring ring{first};
         for (int i = 1; i < half; ++i)
         {
            const auto point = radius * onCircle(pi * static_cast<float>(i) / static_cast<float>(half));
            ring.push_back(builder.add({x * point.y, -point.x, z * point.y}));
         }
         ring.push_back(last);
         return ring;
      };
      Curves curves{curve(1.f, 1.f), curve(-1.f, 1.f), {}, {}};
      curves.lower_right = cross ? curve(1.f, -1.f) : curve(0.f, -1.f);
      curves.lower_left = cross ? curve(-1.f, -1.f) : curves.lower_right;
      return curves;
   };
   const auto outside = curvesAt(pipe.outer);
   const auto inside = curvesAt(pipe.inner);
   const auto joined = [&](const Ring& there, const Ring& back)
   {
      Ring ring(there.begin(), there.end() - 1);
      ring.insert(ring.end(), back.rbegin(), back.rend() - 1);
      return ring;
   };
   const auto addArm = [&](Ring Curves::*there, Ring Curves::*back, const glm::vec3& axis, float length)
   {
      const auto start = joined(outside.*there, outside.*back);
      const auto last = joined(inside.*there, inside.*back);
      const auto ringAt = [&](float radius, float along)
      {
         return builder.placedRing(
            [&](int i)
            {
               const auto point = builder.positions()[start[static_cast<size_t>(i)]];
               return (point - axis * glm::dot(point, axis)) * (radius / pipe.outer) + axis * along;
            }
         );
      };
      const float plain = length - pipe.length;
      const int rows = std::clamp(static_cast<int>(std::lround((plain - 0.5f * pipe.outer) / (0.8f * pipe.outer))), 1, 8);
      const auto between = [&](const Ring& curve, float radius, int row)
      {
         const float share = static_cast<float>(row) / static_cast<float>(rows);
         return builder.placedRing(
            [&](int i)
            {
               const auto point = builder.positions()[curve[static_cast<size_t>(i)]];
               const float along = glm::mix(glm::dot(point, axis), plain, share);
               const auto across = point - axis * glm::dot(point, axis);
               return across * (radius / glm::length(across)) + axis * along;
            }
         );
      };
      builder.start(start);
      for (int row = 1; row < rows; ++row)
      {
         builder.to(between(start, pipe.outer, row));
      }
      for (const auto& point : pipe.end())
      {
         builder.to(ringAt(point.x, length - point.y));
      }
      for (int row = rows - 1; row > 0; --row)
      {
         builder.to(between(last, pipe.inner, row));
      }
      builder.to(last);
   };
   addArm(&Curves::lower_right, &Curves::upper_right, {1.f, 0.f, 0.f}, run);
   addArm(&Curves::upper_left, &Curves::lower_left, {-1.f, 0.f, 0.f}, run);
   addArm(&Curves::upper_right, &Curves::upper_left, {0.f, 0.f, 1.f}, branch);
   if (cross)
   {
      addArm(&Curves::lower_left, &Curves::lower_right, {0.f, 0.f, -1.f}, branch);
   }
   return builder.take();
}

std::optional<PolygonMesh> pipeFlangeMesh(const PartValues& values, int wanted)
{
   const float pipe = 0.5f * values[0];
   const float bore = pipe - std::min(values[1], 0.6f * pipe);
   const float outer = std::max(0.5f * values[2], 1.5f * pipe);
   const float thickness = values[3];
   const float bolts = wholeNumber(values[5]);
   const float edge = std::min(0.04f * (outer - pipe), 0.2f * thickness);
   const float foot = 0.15f * (outer - pipe);
   const float neck = std::max(values[4], thickness + 1.5f * foot);
   const float low = pipe + foot;
   const float high = outer - edge;
   const float circle = 0.5f * (low + high);
   const float room = std::min(0.5f * (high - low), pi * circle / bolts);
   const float hole = std::min(clearanceRadius(values[6]), 0.55f * room);
   const float square = std::min(1.45f * hole, 0.5f * (hole + room));

   const int n = std::clamp(2 * ((wanted + 4) / 8), 2, 6);
   const float gap = 2.f * (pi * circle / bolts - square);
   const int gap_quads = std::clamp(static_cast<int>(std::lround(gap * static_cast<float>(n) / (5.f * square))), 1, 12);
   const Sectors sectors{static_cast<int>(bolts), n, gap_quads, square / circle};
   const int columns = sectors.count();
   PartBuilder builder(columns);
   const auto ring = [&](float radius, float z)
   { return builder.placedRing([&](int i) { return glm::vec3(radius * onCircle(sectors.angle(i)), z); }); };
   std::vector<float> radii{low};
   for (int i = 0; i <= n; ++i)
   {
      radii.push_back(circle + square * (2.f * static_cast<float>(i) / static_cast<float>(n) - 1.f));
   }
   radii.push_back(high);
   std::array<std::vector<Ring>, 2> sides;
   for (size_t side = 0; side < 2; ++side)
   {
      const float z = (side == 0) ? 0.f : thickness;
      for (const float radius : radii)
      {
         sides[side].push_back(ring(radius, z));
      }
      for (size_t row = 0; row + 1 < radii.size(); ++row)
      {
         const bool holes = (row > 0) && (row + 2 < radii.size());
         for (int column = 0; column < columns; ++column)
         {
            if (holes && sectors.inBlock(column))
            {
               continue;
            }
            const auto here = static_cast<size_t>(column);
            const auto next = static_cast<size_t>((column + 1) % columns);
            const auto& inner_ring = sides[side][row];
            const auto& outer_ring = sides[side][row + 1];
            builder.face(inner_ring[here], outer_ring[here], outer_ring[next], inner_ring[next], side == 0);
         }
      }
   }
   for (int bolt = 0; bolt < sectors.sectors; ++bolt)
   {
      const auto out = onCircle(2.f * pi * static_cast<float>(bolt) / bolts);
      const glm::vec2 aside(-out.y, out.x);
      std::array<Ring, 6> rings;  // from the square on the top through the hole to the square on the bottom
      for (const auto& point : squareOutline(n))
      {
         const auto column = static_cast<size_t>(bolt * sectors.perSector() + point.y);
         const auto direction = squareDirection(point, n);
         const auto rim = out * (circle + hole * direction.x) + aside * (hole * direction.y);
         const auto top = sides[1][static_cast<size_t>(point.x) + 1][column];
         const auto bottom = sides[0][static_cast<size_t>(point.x) + 1][column];
         const auto between = 0.5f * (rim + glm::vec2(builder.positions()[top]));
         rings[0].push_back(top);
         rings[1].push_back(builder.add({between, thickness}));
         rings[2].push_back(builder.add({rim, thickness}));
         rings[3].push_back(builder.add({rim, 0.f}));
         rings[4].push_back(builder.add({between, 0.f}));
         rings[5].push_back(bottom);
      }
      for (size_t i = 0; i + 1 < rings.size(); ++i)
      {
         builder.join(rings[i], rings[i + 1]);
      }
   }
   builder.start(sides[0].back());
   builder.to(ring(outer, edge));
   builder.to(ring(outer, thickness - edge));
   builder.to(sides[1].back());
   builder.start(sides[1].front());
   builder.to(ring(pipe, thickness + foot));
   builder.to(ring(pipe, neck));
   builder.to(ring(bore, neck));
   builder.to(ring(bore, 0.f));
   builder.to(sides[0].front());
   builder.dropUnused();
   return builder.take();
}

std::optional<PolygonMesh> handWheelMesh(const PartValues& values, int wanted)
{
   const float bar = std::min(0.5f * values[1], 0.1f * values[0]);
   const float circle = 0.5f * values[0] - bar;
   const int spokes = static_cast<int>(wholeNumber(values[2]));
   const float sector = 2.f * pi / static_cast<float>(spokes);
   const float spoke = 0.45f * bar;
   const float hub = std::clamp(0.5f * values[3], 1.5f * spoke / std::sin(0.4f * sector), 0.27f * values[0]);
   const float bore = std::min(0.5f * values[4], 0.6f * hub);
   const float half = 1.25f * bar;
   const float edge = 0.12f * bar;

   // the rim and the hub leave out a block of quads for every spoke, which ends in the same number of vertices
   const int n = std::clamp((wanted + 8) / 16, 2, 4);
   const float reach = std::min(0.75f * bar / (circle - bar), 0.35f * sector);
   const float gap = (sector - 2.f * reach) / (2.f * pi) * static_cast<float>(wanted);
   const Sectors rim_sectors{spokes, n, std::max(2, static_cast<int>(std::lround(gap))), reach};
   const int around = 4 * n;
   PartBuilder builder(around);
   const auto rimPoint = [&](int line, int row)
   {
      const auto section = onCircle(0.75f * pi + 0.5f * pi * static_cast<float>(row) / static_cast<float>(n));
      return glm::vec3((circle + bar * section.x) * onCircle(rim_sectors.angle(line)), half + bar * section.y);
   };
   std::vector<Ring> rim;
   for (int line = 0; line < rim_sectors.count(); ++line)
   {
      rim.push_back(builder.placedRing([&](int row) { return rimPoint(line, row); }));
   }
   for (int line = 0; line < rim_sectors.count(); ++line)
   {
      const auto& here = rim[static_cast<size_t>(line)];
      const auto& next = rim[static_cast<size_t>((line + 1) % rim_sectors.count())];
      for (int row = rim_sectors.inBlock(line) ? n : 0; row < around; ++row)
      {
         const auto a = static_cast<size_t>(row);
         const auto b = static_cast<size_t>((row + 1) % around);
         builder.face(here[a], next[a], next[b], here[b], false);
      }
   }

   const float block = 1.5f * spoke;
   const float hub_reach = std::asin(block / hub);
   const float hub_gap = (sector - 2.f * hub_reach) / (2.f * pi) * static_cast<float>(wanted);
   const Sectors hub_sectors{spokes, n, std::max(1, static_cast<int>(std::lround(hub_gap))), hub_reach};
   builder.setSegments(hub_sectors.count());
   const auto ring = [&](float radius, float z)
   { return builder.placedRing([&](int i) { return glm::vec3(radius * onCircle(hub_sectors.angle(i)), z); }); };
   std::vector<Ring> wall;
   for (int row = 0; row <= n; ++row)
   {
      wall.push_back(ring(hub, half + block * (2.f * static_cast<float>(row) / static_cast<float>(n) - 1.f)));
      for (int column = 0; (row > 0) && (column < hub_sectors.count()); ++column)
      {
         if (!hub_sectors.inBlock(column))
         {
            const auto here = static_cast<size_t>(column);
            const auto next = static_cast<size_t>((column + 1) % hub_sectors.count());
            const auto& lower = wall[static_cast<size_t>(row) - 1];
            const auto& upper = wall.back();
            builder.face(lower[here], lower[next], upper[next], upper[here], false);
         }
      }
   }
   builder.start(wall.back());
   for (const auto& point : std::array<glm::vec2, 6>{
           {{hub, 2.f * half - edge}, {hub - edge, 2.f * half}, {bore, 2.f * half}, {bore, 0.f}, {hub - edge, 0.f}, {hub, edge}}
        })
   {
      builder.to(ring(point.x, point.y));
   }
   builder.to(wall.front());

   builder.setSegments(around);
   for (int number = 0; number < spokes; ++number)
   {
      const auto out = onCircle(sector * static_cast<float>(number));
      const glm::vec2 aside(-out.y, out.x);
      Ring rim_block;
      Ring hub_block;
      std::vector<glm::vec3> rim_end;  // (along the spoke, across it, height): where the bar meets the rim and the hub
      std::vector<glm::vec3> hub_end;
      for (const auto& point : squareOutline(n))
      {
         rim_block.push_back(rim[static_cast<size_t>(number * rim_sectors.perSector() + point.x)][static_cast<size_t>(point.y)]);
         hub_block.push_back(wall[static_cast<size_t>(n - point.y)][static_cast<size_t>(number * hub_sectors.perSector() + point.x)]);
         const auto across = spoke * squareDirection(point, n) * glm::vec2(1.f, -1.f);
         const float ring_radius = circle - std::sqrt(bar * bar - across.y * across.y);
         rim_end.emplace_back(std::sqrt(ring_radius * ring_radius - across.x * across.x), across);
         hub_end.emplace_back(std::sqrt(hub * hub - across.x * across.x), across);
      }
      builder.start(rim_block);
      constexpr int rows = 3;
      for (int row = 0; row <= rows; ++row)
      {
         builder.to(builder.placedRing(
            [&](int i)
            {
               const auto place = static_cast<size_t>(i);
               const auto point = glm::mix(rim_end[place], hub_end[place], static_cast<float>(row) / static_cast<float>(rows));
               return glm::vec3(out * point.x + aside * point.y, half + point.z);
            }
         ));
      }
      builder.to(hub_block);
   }
   builder.dropUnused();
   return builder.take();
}
