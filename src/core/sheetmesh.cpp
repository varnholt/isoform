#include "core/sheetmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

#include "core/partbuilder.h"

namespace
{
constexpr float quarter = 0.5f * std::numbers::pi_v<float>;

/// \brief a stretch of the grid with a fixed number of quads: the square round a hole or a bend.
struct Block
{
   float from;
   float to;
   int quads;
};

/// \brief adds lines up to `to`, about `spacing` apart.
void fill(std::vector<float>& lines, float to, float spacing)
{
   const float from = lines.back();
   const int count = std::max(1, static_cast<int>(std::lround((to - from) / spacing)));
   for (int i = 1; i <= count; ++i)
   {
      lines.push_back(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(count)));
   }
}

/// \brief returns the grid's lines in one direction. Where there is room between a rounded corner and the first block,
/// some lines go with the corner's own quads.
std::vector<float>
gridLines(float from, float to, const std::vector<Block>& blocks, float first_corner, float last_corner, int corner_quads, float spacing)
{
   const auto cornerLines = [&](float corner, float room)
   {
      std::vector<float> result;
      for (int i = 1; (i <= corner_quads) && (corner > 0.f) && (room > 1.3f * corner); ++i)
      {
         result.push_back(corner * static_cast<float>(i) / static_cast<float>(corner_quads));
      }
      return result;
   };
   std::vector<float> lines{from};
   for (const float line : cornerLines(first_corner, blocks.front().from - from))
   {
      lines.push_back(from + line);
   }
   for (const auto& block : blocks)
   {
      if (block.from > lines.back() + 1e-4f * (to - from))
      {
         fill(lines, block.from, spacing);
      }
      lines.back() = block.from;
      fill(lines, block.to, (block.to - block.from) / static_cast<float>(block.quads));
   }
   auto last = cornerLines(last_corner, to - blocks.back().to);
   if (!last.empty())
   {
      fill(lines, to - last.back(), spacing);
      last.pop_back();
      for (auto line = last.rbegin(); line != last.rend(); ++line)
      {
         lines.push_back(to - *line);
      }
      lines.push_back(to);
      return lines;
   }
   fill(lines, to, spacing);
   return lines;
}

/// \brief moves the lines of a grid out to the sheet's edge: the ones next to a rounded corner go onto its arc.
std::vector<float> edgeLines(const std::vector<float>& lines, float from, float to, float first_corner, float last_corner, int corner_quads)
{
   const auto onArc = [corner_quads](float corner, size_t i)
   { return corner * (1.f - std::cos(0.5f * quarter * (1.f + static_cast<float>(i) / static_cast<float>(corner_quads)))); };
   auto result = lines;
   result.front() = from;
   result.back() = to;
   const auto last = lines.size() - 1;
   const auto quads = static_cast<size_t>(corner_quads);
   for (size_t i = 0; (first_corner > 0.f) && (i <= quads); ++i)
   {
      result[i] = from + onArc(first_corner, i);
   }
   for (size_t i = 0; (last_corner > 0.f) && (i <= quads); ++i)
   {
      result[last - i] = to - onArc(last_corner, i);
   }
   // the lines after a corner keep their place unless the corner reaches past it
   const size_t first_line = (first_corner > 0.f) ? quads + 1 : 1;
   for (size_t i = first_line; i <= last / 2; ++i)
   {
      result[i] = std::max(result[i], result[i - 1] + 0.25f * (lines[i] - lines[i - 1]));
   }
   const size_t last_line = (last_corner > 0.f) ? quads + 1 : 1;
   for (size_t i = last_line; i <= last / 2; ++i)
   {
      result[last - i] = std::min(result[last - i], result[last - i + 1] - 0.25f * (lines[last - i + 1] - lines[last - i]));
   }
   return result;
}

/// \brief returns how far the holes at these places are from the edges and half way to each other.
float roomRound(const std::vector<float>& places, float from, float to)
{
   float room = std::min(places.front() - from, to - places.back());
   for (size_t i = 1; i < places.size(); ++i)
   {
      room = std::min(room, 0.5f * (places[i] - places[i - 1]));
   }
   return room;
}
}  // namespace

std::optional<PolygonMesh> sheetMesh(const Sheet& sheet, int wanted, const std::function<glm::vec3(const glm::vec3&)>& place, bool mirrored)
{
   // `n` quads on each side of the square round a hole; half as many on each half of a rounded corner
   const int n = std::clamp(2 * ((wanted + 4) / 8), 2, 8);
   const int corner_quads = n / 2;
   const float widest = std::max(sheet.hole, sheet.head);
   float room = std::min(roomRound(sheet.along, sheet.begin, sheet.end), roomRound(sheet.across, -sheet.half_width, sheet.half_width));
   for (const auto& bend : sheet.bends)
   {
      for (const float u : sheet.along)
      {
         room = std::min(room, (u < bend.from) ? bend.from - u : u - bend.to);
      }
   }
   if ((sheet.hole <= 0.f) || (room < 1.1f * widest))
   {
      return std::nullopt;
   }
   const float corner = std::max(sheet.begin_corner, sheet.end_corner);
   const float free = room - widest;
   // the grid's corners have to stay inside the rounded ones, so these may take more of the room beside a hole
   const float margin = (corner > 0.f) ? std::min(0.6f * corner, 0.75f * free) : std::min(0.3f * widest, 0.4f * free);
   if (margin < 0.32f * corner)
   {
      return std::nullopt;
   }
   const float square = std::min(widest + 0.5f * (free - margin), 1.6f * widest);
   const float cell = 2.f * square / static_cast<float>(n);

   std::vector<Block> along;
   for (const float u : sheet.along)
   {
      along.push_back({u - square, u + square, n});
   }
   for (const auto& bend : sheet.bends)
   {
      // a wide bend gets more quads than one round a sheet's corner
      const float fine = std::min(12.f * bend.quarters, (bend.to - bend.from) / cell);
      const float quads = std::max(bend.quarters * static_cast<float>(n), fine);
      along.push_back({bend.from, bend.to, std::max(2, static_cast<int>(std::lround(quads)))});
   }
   std::ranges::sort(along, {}, &Block::from);
   std::vector<Block> across;
   for (const float v : sheet.across)
   {
      across.push_back({v - square, v + square, n});
   }
   const float spacing = std::max(2.5f * cell, 0.06f * std::max(sheet.end - sheet.begin, 2.f * sheet.half_width));
   const float half = sheet.half_width;
   const auto us = gridLines(
      sheet.begin + margin, sheet.end - margin, along, sheet.begin_corner - margin, sheet.end_corner - margin, corner_quads, spacing
   );
   const auto vs = gridLines(margin - half, half - margin, across, corner - margin, corner - margin, corner_quads, spacing);
   const int columns = static_cast<int>(us.size()) - 1;
   const int rows = static_cast<int>(vs.size()) - 1;

   PartBuilder builder(4);
   const auto add = [&](glm::vec2 uv, float w) { return builder.add(place({uv, w})); };
   const std::array<float, 2> levels{0.f, sheet.thickness};
   std::array<Ring, 2> grid;
   for (size_t side = 0; side < 2; ++side)
   {
      for (const float v : vs)
      {
         for (const float u : us)
         {
            grid[side].push_back(add({u, v}, levels[side]));
         }
      }
   }
   const auto index = [&](int a, int b) { return static_cast<size_t>(b * (columns + 1) + a); };
   const auto firstLine = [](const std::vector<float>& lines, float value)
   {
      const auto nearest = std::ranges::min_element(lines, {}, [value](float line) { return std::abs(line - value); });
      return static_cast<int>(nearest - lines.begin());
   };
   /// the points round a rectangle of the grid, counter-clockwise seen from the top
   const auto outline = [](glm::ivec2 low, glm::ivec2 size)
   {
      std::vector<glm::ivec2> points;
      for (int i = 0; i < size.x; ++i)
      {
         points.push_back(low + glm::ivec2(i, 0));
      }
      for (int i = 0; i < size.y; ++i)
      {
         points.push_back(low + glm::ivec2(size.x, i));
      }
      for (int i = size.x; i > 0; --i)
      {
         points.push_back(low + glm::ivec2(i, size.y));
      }
      for (int i = size.y; i > 0; --i)
      {
         points.push_back(low + glm::ivec2(0, i));
      }
      return points;
   };

   std::vector<bool> drilled(static_cast<size_t>((columns + 1) * (rows + 1)), false);
   for (const float u : sheet.along)
   {
      for (const float v : sheet.across)
      {
         const glm::ivec2 low(firstLine(us, u - square), firstLine(vs, v - square));
         for (int b = 0; b < n; ++b)
         {
            for (int a = 0; a < n; ++a)
            {
               drilled[index(low.x + a, low.y + b)] = true;
            }
         }
         // from the square's edge on the top to the hole, down its wall and back to the square on the bottom
         const float cone = (sheet.head > 0.f) ? sheet.head - sheet.hole : 0.f;
         const float top_radius = (cone > 0.f) ? sheet.head : sheet.hole;
         std::vector<Ring> rings((cone > 0.f) ? 7 : 6);
         for (const auto& point : outline(low, {n, n}))
         {
            const glm::vec2 centre(u, v);
            const auto corner_point = glm::vec2(us[static_cast<size_t>(point.x)], vs[static_cast<size_t>(point.y)]);
            const auto share = (corner_point - centre) / square;
            const auto out = glm::normalize(glm::tan(0.5f * quarter * share));
            const auto between = [&](float radius) { return glm::mix(corner_point, centre + radius * out, 0.5f); };
            size_t ring = 0;
            rings[ring++].push_back(grid[1][index(point.x, point.y)]);
            rings[ring++].push_back(add(between(top_radius), sheet.thickness));
            rings[ring++].push_back(add(centre + top_radius * out, sheet.thickness));
            if (cone > 0.f)
            {
               rings[ring++].push_back(add(centre + sheet.hole * out, sheet.thickness - cone));
            }
            rings[ring++].push_back(add(centre + sheet.hole * out, 0.f));
            rings[ring++].push_back(add(between(sheet.hole), 0.f));
            rings[ring++].push_back(grid[0][index(point.x, point.y)]);
         }
         for (size_t ring = 0; ring + 1 < rings.size(); ++ring)
         {
            builder.join(rings[ring], rings[ring + 1]);
         }
      }
   }
   for (int b = 0; b < rows; ++b)
   {
      for (int a = 0; a < columns; ++a)
      {
         for (size_t side = 0; (side < 2) && !drilled[index(a, b)]; ++side)
         {
            const auto at = [&](int da, int db) { return grid[side][index(a + da, b + db)]; };
            builder.face(at(0, 0), at(1, 0), at(1, 1), at(0, 1), side == 0);
         }
      }
   }

   // the edge: along the sides the grid's lines go straight out
   const auto edge_u = edgeLines(us, sheet.begin, sheet.end, sheet.begin_corner, sheet.end_corner, corner_quads);
   const auto low_v = edgeLines(vs, -half, half, sheet.begin_corner, sheet.begin_corner, corner_quads);
   const auto high_v = edgeLines(vs, -half, half, sheet.end_corner, sheet.end_corner, corner_quads);
   const auto inset = [&](float corner_radius, int steps)
   {
      const float angle = 0.5f * quarter * (1.f + static_cast<float>(steps) / static_cast<float>(corner_quads));
      return (steps < corner_quads) ? corner_radius * (1.f - std::sin(angle)) : 0.f;
   };
   std::array<Ring, 4> edges;  // the grid's edge and the sheet's on the bottom, then the sheet's and the grid's on the top
   for (const auto& point : outline({0, 0}, {columns, rows}))
   {
      const bool at_side = (point.y == 0) || (point.y == rows);
      glm::vec2 uv;
      if (at_side)
      {
         const bool near_begin = point.x < columns - point.x;
         const float radius = near_begin ? sheet.begin_corner : sheet.end_corner;
         const float in = inset(radius, std::min(point.x, columns - point.x));
         uv = {edge_u[static_cast<size_t>(point.x)], (point.y == 0) ? in - half : half - in};
      }
      else
      {
         const bool begin = point.x == 0;
         const float in = inset(begin ? sheet.begin_corner : sheet.end_corner, std::min(point.y, rows - point.y));
         uv = {begin ? sheet.begin + in : sheet.end - in, (begin ? low_v : high_v)[static_cast<size_t>(point.y)]};
      }
      const auto inner = index(point.x, point.y);
      edges[0].push_back(grid[0][inner]);
      edges[1].push_back(add(uv, 0.f));
      edges[2].push_back(add(uv, sheet.thickness));
      edges[3].push_back(grid[1][inner]);
   }
   for (size_t i = 0; i + 1 < edges.size(); ++i)
   {
      builder.join(edges[i], edges[i + 1]);
   }
   builder.dropUnused();
   auto mesh = builder.take();
   for (auto& face : mesh.faces)
   {
      if (mirrored)
      {
         std::swap(face.corners[1], face.corners[3]);
      }
   }
   return mesh;
}

SheetPath& SheetPath::straight(float length)
{
   _pieces.push_back({_end, _length, 0.f});
   _end = moved(_pieces.back(), length);
   _length += length;
   return *this;
}

SheetPath& SheetPath::turn(float radius, float quarters)
{
   _pieces.push_back({_end, _length, radius});
   const float length = quarters * quarter * std::abs(radius);
   _end = moved(_pieces.back(), length);
   _bends.push_back({_length, _length + length, quarters});
   _length += length;
   return *this;
}

glm::vec2 SheetPath::at(float distance, float aside) const
{
   auto piece = std::ranges::upper_bound(_pieces, distance, {}, &Piece::from);
   const auto& found = (piece == _pieces.begin()) ? *piece : *(piece - 1);
   const auto place = moved(found, distance - found.from);
   return place.point + aside * glm::vec2(-place.heading.y, place.heading.x);
}

SheetPath::Place SheetPath::moved(const Piece& piece, float distance)
{
   const auto& [point, heading] = piece.start;
   if (piece.radius == 0.f)
   {
      return {point + distance * heading, heading};
   }
   const glm::vec2 left(-heading.y, heading.x);
   const float angle = distance / piece.radius;
   return {
      point + piece.radius * (std::sin(angle) * heading + (1.f - std::cos(angle)) * left),
      std::cos(angle) * heading + std::sin(angle) * left
   };
}
