#include "core/outlinecurve.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <optional>

#include "core/parameter.h"

namespace
{
constexpr float tiny_length = 1e-6f;
constexpr float tiny_squared = 1e-12f;
constexpr float tiny_divisor = 1e-9f;
constexpr float max_tangent_length = 4.0f;  // times the chord, where the biarc's tangents turn back on it
constexpr float straight_turn = 1e-4f;
constexpr float min_sagitta =
   1e-4f;  // mm; an arc bulging less than this from its chord counts as a line      // radians; a piece bending less is drawn as a line

float cross(const glm::vec2& a, const glm::vec2& b)
{
   return a.x * b.y - a.y * b.x;
}

/// \brief signed curvature of the arc from p, leaving along unit tangent t, to q (0 for a line).
float curvature(const glm::vec2& p, const glm::vec2& t, const glm::vec2& q)
{
   const glm::vec2 u = q - p;
   return 2.0f * cross(t, u) / std::max(glm::dot(u, u), tiny_squared);
}

/// \brief returns the distance from x to the chord of a piece, the straight line from its start to its end.
float chordDistance(const outlinecurve::Piece& piece, const glm::vec2& x)
{
   const glm::vec2 u = piece.end - piece.start;
   const float along = std::clamp(glm::dot(x - piece.start, u) / std::max(glm::dot(u, u), tiny_squared), 0.0f, 1.0f);
   return glm::length(x - (piece.start + along * u));
}

/// \brief returns whether x is inside the polygon of the pieces' chords: iq's crossing test, as the shader runs it.
bool insideChords(const std::vector<outlinecurve::Piece>& pieces, const glm::vec2& x)
{
   bool inside = false;
   for (const auto& piece : pieces)
   {
      const glm::vec2 u = piece.end - piece.start;
      if (glm::dot(u, u) < tiny_squared)
      {
         continue;
      }
      const glm::vec2 w = x - piece.start;
      const bool above_start = x.y >= piece.start.y;
      const bool below_end = x.y < piece.end.y;
      const bool left = u.x * w.y > u.y * w.x;
      if ((above_start && below_end && left) || (!above_start && !below_end && !left))
      {
         inside = !inside;
      }
   }
   return inside;
}

/// \brief where a point's outline arrives (a, along ta) and leaves (b, along tb); a == b unless the corner is rounded.
struct Anchors
{
   glm::vec2 a{0.0f};
   glm::vec2 ta{1.0f, 0.0f};
   glm::vec2 b{0.0f};
   glm::vec2 tb{1.0f, 0.0f};
};

Anchors anchors(const glm::vec3& prev, const glm::vec3& here, const glm::vec3& next)
{
   const glm::vec2 corner(here);
   const glm::vec2 e0 = corner - glm::vec2(prev);
   const glm::vec2 e1 = glm::vec2(next) - corner;
   const float l0 = std::max(glm::length(e0), tiny_length);
   const float l1 = std::max(glm::length(e1), tiny_length);
   Anchors result;
   if (outlinecurve::isSmooth(here))
   {
      // the tangent of the circle through the three points (exact for even spacing, close otherwise)
      glm::vec2 t = e0 * (l1 / l0) + e1 * (l0 / l1);
      t = (glm::dot(t, t) > tiny_squared) ? glm::normalize(t) : e1 / l1;
      result = {corner, t, corner, t};
      return result;
   }
   // the arc of radius here.z inside the corner, starting at most halfway along each edge
   const glm::vec2 u = -e0 / l0;
   const glm::vec2 v = e1 / l1;
   const float cos_angle = std::clamp(glm::dot(u, v), -1.0f, 1.0f);
   const float half_sin = std::sqrt(0.5f * (1.0f - cos_angle));
   const float half_cos = std::sqrt(0.5f * (1.0f + cos_angle));
   const float along = std::min(here.z * half_cos / std::max(half_sin, tiny_length), 0.5f * std::min(l0, l1));
   result.a = corner + u * along;
   result.b = corner + v * along;
   result.ta = e0 / l0;
   result.tb = v;
   return result;
}

void addPiece(std::vector<outlinecurve::Piece>& pieces, const glm::vec2& start, const glm::vec2& tangent, const glm::vec2& end, int edge)
{
   const glm::vec2 chord = end - start;
   if (glm::dot(chord, chord) >= tiny_squared)
   {
      pieces.push_back({start, tangent, end, edge});
   }
}

/// \brief the biarc from p0 (along t0) to p1 (along t1): two arcs with tangents of equal length d.
void addBiarc(
   std::vector<outlinecurve::Piece>& pieces,
   const glm::vec2& p0,
   const glm::vec2& t0,
   const glm::vec2& p1,
   const glm::vec2& t1,
   int edge
)
{
   const glm::vec2 v = p1 - p0;
   const float vv = glm::dot(v, v);
   const float vt = glm::dot(v, t0 + t1);
   const float root = std::sqrt(std::max(vt * vt + 2.0f * (1.0f - glm::dot(t0, t1)) * vv, 0.0f));
   const float d = std::min(vv / std::max(vt + root, tiny_divisor), max_tangent_length * std::sqrt(vv));
   const glm::vec2 joint = 0.5f * (p0 + d * t0 + p1 - d * t1);
   const glm::vec2 chord = p1 - joint;
   const float chord_length = glm::length(chord);
   const glm::vec2 w = (chord_length > tiny_divisor) ? chord / chord_length : t1;
   addPiece(pieces, p0, t0, joint, edge);
   addPiece(pieces, joint, 2.0f * glm::dot(t1, w) * w - t1, p1, edge);
}
}  // namespace

namespace outlinecurve
{
// Both the shader and the editor measure the same polyline. Its signed distance is 1-Lipschitz.
std::vector<glm::vec3> flatten(const std::vector<glm::vec3>& points, std::vector<int>* edges)
{
   const int count = static_cast<int>(points.size());
   std::vector<glm::vec3> result;
   auto append = [&](glm::vec3 p, int edge)
   {
      result.push_back(p);
      if (edges)
      {
         edges->push_back(edge);
      }
   };
   const auto at = [&](int i) { return points[(i + count) % count]; };
   // If point reordering leaves a run of more than two controls, keep them as ordinary corners.
   bool invalid = std::ranges::count_if(points, [](auto p) { return p.z != handle; }) < 2;
   for (int i = 0; i < count && !invalid; ++i)
   {
      invalid = at(i).z == handle && at(i + 1).z == handle && at(i + 2).z == handle;
   }
   if (invalid)
   {
      for (int i = 0; i < count; ++i)
      {
         auto p = at(i);
         if (p.z == handle)
         {
            p.z = 0;
         }
         append(p, i);
      }
      return result;
   }
   for (int i = 0; i < count; ++i)
   {
      if (at(i).z == handle)
      {
         continue;
      }
      auto anchor = at(i);
      if (at(i - 1).z == handle || at(i + 1).z == handle)
      {
         anchor.z = 0;
      }
      append(anchor, i);
      if (at(i + 1).z != handle)
      {
         continue;
      }
      const bool cubic = at(i + 2).z == handle;
      const glm::vec2 a(anchor), b(at(i + 1)), c(at(i + 2)), d(at(i + 3));
      for (int j = 1; j < bezier_steps; ++j)
      {
         const float t = static_cast<float>(j) / bezier_steps;
         const float u = 1.0f - t;
         const glm::vec2 p =
            cubic ? u * u * u * a + 3.0f * u * u * t * b + 3.0f * u * t * t * c + t * t * t * d : u * u * a + 2.0f * u * t * b + t * t * c;
         append(glm::vec3(p, 0), i);
      }
   }
   return result;
}

std::vector<Piece> pieces(const std::vector<glm::vec3>& points)
{
   if (std::ranges::any_of(points, [](auto p) { return p.z == handle; }))
   {
      std::vector<int> edges;
      auto curve = pieces(flatten(points, &edges));
      for (auto& piece : curve)
      {
         piece.edge = edges[piece.edge];
      }
      return curve;
   }
   std::vector<Piece> result;
   const int count = static_cast<int>(points.size());
   if (count < 3)
   {
      return result;
   }
   const auto at = [&](int i) { return points[static_cast<std::size_t>((i + count) % count)]; };
   Anchors leaving = anchors(at(-1), at(0), at(1));
   for (int i = 0; i < count; ++i)
   {
      const Anchors arriving = anchors(at(i), at(i + 1), at(i + 2));
      addBiarc(result, leaving.b, leaving.tb, arriving.a, arriving.ta, i);
      addPiece(result, arriving.a, arriving.ta, arriving.b, (i + 1) % count);
      leaving = arriving;
   }
   return result;
}

std::vector<glm::vec2> sample(const Piece& piece, float max_turn)
{
   const glm::vec2 chord = piece.end - piece.start;
   const float chord_length = glm::length(chord);
   // an arc turns twice the angle between its tangent and its chord
   const float turn = 2.0f * std::atan2(cross(piece.tangent, chord), glm::dot(piece.tangent, chord));
   if (std::abs(turn) < straight_turn)
   {
      return {piece.start, piece.end};
   }
   const float half = 0.5f * turn;
   const float arc_length = chord_length * half / std::sin(half);
   const float k = turn / arc_length;
   const glm::vec2 normal(-piece.tangent.y, piece.tangent.x);
   const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(turn) / std::max(max_turn, straight_turn))));
   std::vector<glm::vec2> result;
   for (int i = 0; i <= steps; ++i)
   {
      const float angle = turn * static_cast<float>(i) / static_cast<float>(steps);
      result.push_back(piece.start + piece.tangent * (std::sin(angle) / k) + normal * ((1.0f - std::cos(angle)) / k));
   }
   result.back() = piece.end;
   return result;
}

glm::vec3 boundingCircle(const Piece& piece)
{
   constexpr float max_turn = 0.05f;  // radians between samples; the arc bulges less than 0.0004 of a radius between them
   constexpr float slack = 1e-3f;     // of the chord, for that bulge and for rounding
   constexpr float slack_mm = 1e-4f;
   const glm::vec2 centre = 0.5f * (piece.start + piece.end);
   auto radius = 0.0f;
   for (const auto& point : sample(piece, max_turn))
   {
      radius = std::max(radius, glm::length(point - centre));
   }
   return {centre, radius + slack * glm::length(piece.end - piece.start) + slack_mm};
}

std::vector<Loop> loops(const std::vector<Piece>& pieces)
{
   std::vector<Loop> result;
   for (std::size_t i = 0; i < pieces.size(); ++i)
   {
      if ((i == 0) || (pieces[i].start != pieces[i - 1].end))
      {
         result.push_back({i, 0});
      }
      ++result.back().count;
   }
   for (auto& loop : result)
   {
      std::vector<glm::vec3> circles;
      for (std::size_t i = 0; i < loop.count; ++i)
      {
         circles.push_back(boundingCircle(pieces[loop.first + i]));
      }
      glm::vec2 low(circles.front());
      glm::vec2 high = low;
      for (const auto& circle : circles)
      {
         low = glm::min(low, glm::vec2(circle) - circle.z);
         high = glm::max(high, glm::vec2(circle) + circle.z);
      }
      const glm::vec2 centre = 0.5f * (low + high);
      float radius = 0.0f;
      for (const auto& circle : circles)
      {
         radius = std::max(radius, glm::distance(centre, glm::vec2(circle)) + circle.z);
      }
      loop.bound = {centre, radius};
   }
   return result;
}

PieceGrid pieceGrid(const std::vector<Piece>& pieces, int max_cells)
{
   PieceGrid grid;
   if (pieces.empty() || (max_cells < 1))
   {
      return grid;
   }
   std::vector<glm::vec3> bounds;
   glm::vec2 low(1e20f);
   glm::vec2 high(-1e20f);
   for (const auto& piece : pieces)
   {
      const auto bound = boundingCircle(piece);
      bounds.push_back(bound);
      low = glm::min(low, glm::vec2(bound) - bound.z);
      high = glm::max(high, glm::vec2(bound) + bound.z);
   }
   const auto size = high - low;
   grid.cell_size = std::max(std::max(size.x, size.y) / static_cast<float>(max_cells), 1e-6f);
   grid.origin = low;
   grid.columns = std::clamp(static_cast<int>(std::ceil(size.x / grid.cell_size)), 1, max_cells);
   grid.rows = std::clamp(static_cast<int>(std::ceil(size.y / grid.cell_size)), 1, max_cells);
   // margins for rounding: a cell is taken a little larger than it is, and a piece a little nearer
   const float margin = 1e-3f * grid.cell_size + 1e-5f;
   for (auto row = 0; row < grid.rows; ++row)
   {
      for (auto column = 0; column < grid.columns; ++column)
      {
         const glm::vec2 cell_low = grid.origin + grid.cell_size * glm::vec2(column, row) - margin;
         const glm::vec2 cell_high = cell_low + grid.cell_size + 2.0f * margin;
         const std::array<glm::vec2, 4> corners{
            cell_low, glm::vec2(cell_high.x, cell_low.y), glm::vec2(cell_low.x, cell_high.y), cell_high
         };
         // no point of the cell is farther than this from its nearest piece: an end of each piece lies on it
         auto farthest_nearest = 1e20f;
         std::vector<float> nearest(pieces.size());
         for (std::size_t i = 0; i < pieces.size(); ++i)
         {
            auto farthest = 0.0f;
            for (const auto& corner : corners)
            {
               farthest = std::max(farthest, std::min(glm::length(corner - pieces[i].start), glm::length(corner - pieces[i].end)));
            }
            farthest_nearest = std::min(farthest_nearest, farthest);
            const glm::vec2 centre(bounds[i]);
            nearest[i] = std::max(glm::length(centre - glm::clamp(centre, cell_low, cell_high)) - bounds[i].z, 0.0f);
         }
         std::vector<int> candidates;
         std::vector<int> reaching;
         for (std::size_t i = 0; i < pieces.size(); ++i)
         {
            if (nearest[i] <= farthest_nearest + margin)
            {
               candidates.push_back(static_cast<int>(i));
            }
            // the chord and the bulge lie within the circle: a piece whose circle misses the cell can neither cross
            // the segment from the anchor nor hold a point of the cell in its bulge
            else if (nearest[i] <= margin)
            {
               reaching.push_back(static_cast<int>(i));
            }
         }
         // nearest first, so the far ones are skipped by their circles sooner
         std::sort(candidates.begin(), candidates.end(), [&nearest](int a, int b) { return nearest[a] < nearest[b]; });
         grid.first.push_back(static_cast<int>(grid.entries.size()));
         // deep inside a round outline nearly every piece is about as near; such a cell reads every piece instead of
         // a list, which keeps the grid small enough to fit
         const auto listed = candidates.size() + reaching.size();
         if (3 * listed > pieces.size())
         {
            grid.count.push_back(-1);
         }
         else
         {
            grid.count.push_back(static_cast<int>(listed));
            grid.entries.insert(grid.entries.end(), candidates.begin(), candidates.end());
            grid.entries.insert(grid.entries.end(), reaching.begin(), reaching.end());
         }
         // the anchor: of a few points inside the cell, the one farthest from every chord, so the GPU's rounding
         // cannot put it on the other side of one
         auto anchor = 0.5f * (cell_low + cell_high);
         auto clearance = -1.0f;
         for (const auto fx : {0.5f, 0.3f, 0.7f})
         {
            for (const auto fy : {0.5f, 0.3f, 0.7f})
            {
               const auto point = glm::mix(cell_low, cell_high, glm::vec2(fx, fy));
               auto nearest_chord = 1e20f;
               for (std::size_t i = 0; i < pieces.size(); ++i)
               {
                  if (nearest[i] <= margin)
                  {
                     nearest_chord = std::min(nearest_chord, chordDistance(pieces[i], point));
                  }
               }
               if (nearest_chord > clearance)
               {
                  clearance = nearest_chord;
                  anchor = point;
               }
            }
         }
         grid.anchor.push_back(anchor);
         grid.anchor_inside.push_back(insideChords(pieces, anchor));
      }
   }
   return grid;
}

namespace
{
struct BezierEdge
{
   bool cubic = false;
   glm::vec2 a{0.0f};
   glm::vec2 b{0.0f};
   glm::vec2 c{0.0f};
   glm::vec2 d{0.0f};

   glm::vec2 at(float t) const
   {
      const float u = 1.0f - t;
      if (cubic)
      {
         return u * u * u * a + 3.0f * u * u * t * b + 3.0f * u * t * t * c + t * t * t * d;
      }
      return u * u * a + 2.0f * u * t * b + t * t * c;
   }
};

/// \brief the Bezier on the edge that starts at point index, as flatten reads it; empty when the edge is straight.
std::optional<BezierEdge> bezierEdge(const std::vector<glm::vec3>& points, int index)
{
   const int count = static_cast<int>(points.size());
   const auto at = [&](int i) { return points[static_cast<std::size_t>((i + count) % count)]; };
   if ((count < 2) || (at(index + 1).z != outlinecurve::handle))
   {
      return std::nullopt;
   }
   BezierEdge edge;
   edge.a = glm::vec2(at(index));
   edge.b = glm::vec2(at(index + 1));
   if (at(index + 2).z == outlinecurve::handle)
   {
      edge.cubic = true;
      edge.c = glm::vec2(at(index + 2));
      edge.d = glm::vec2(at(index + 3));
   }
   else
   {
      edge.c = glm::vec2(at(index + 2));
   }
   return edge;
}

// Splits the Bezier at t and writes the two halves in place of the old edge; returns the new anchor's index.
int splitBezier(std::vector<glm::vec3>& points, int index, const BezierEdge& edge, float t)
{
   const int added = edge.cubic ? 3 : 2;
   if (static_cast<int>(points.size()) + added > max_list_points)
   {
      return -1;
   }
   const auto at = [&](int i) { return points.begin() + i; };
   const int count = static_cast<int>(points.size());
   const glm::vec2 q0 = glm::mix(edge.a, edge.b, t);
   const glm::vec2 q1 = glm::mix(edge.b, edge.c, t);
   if (!edge.cubic)
   {
      // a, q0, anchor, q1, c: two quadratic parts
      const glm::vec2 anchor = glm::mix(q0, q1, t);
      points[static_cast<std::size_t>((index + 1) % count)] = glm::vec3(q0, outlinecurve::handle);
      const int anchor_index = (index + 2) % count;
      points.insert(at(anchor_index), {glm::vec3(anchor, 0.0f), glm::vec3(q1, outlinecurve::handle)});
      return anchor_index;
   }
   // a, q0, r0, anchor, r1, q2, d: two cubic parts
   const glm::vec2 q2 = glm::mix(edge.c, edge.d, t);
   const glm::vec2 r0 = glm::mix(q0, q1, t);
   const glm::vec2 r1 = glm::mix(q1, q2, t);
   const glm::vec2 anchor = glm::mix(r0, r1, t);
   points[static_cast<std::size_t>((index + 1) % count)] = glm::vec3(q0, outlinecurve::handle);
   points[static_cast<std::size_t>((index + 2) % count)] = glm::vec3(r0, outlinecurve::handle);
   const int anchor_index = (index + 3) % count;
   // the split point's handles are in line, so it starts smooth: dragging one of them turns the other with it
   points.insert(
      at(anchor_index), {glm::vec3(anchor, outlinecurve::smooth), glm::vec3(r1, outlinecurve::handle), glm::vec3(q2, outlinecurve::handle)}
   );
   return anchor_index;
}

float nearestOnBezier(const BezierEdge& edge, const glm::vec2& position)
{
   constexpr int samples = 64;
   float best_t = 0.0f;
   float best = glm::dot(edge.at(0.0f) - position, edge.at(0.0f) - position);
   for (int i = 1; i <= samples; ++i)
   {
      const float t = static_cast<float>(i) / samples;
      const glm::vec2 p = edge.at(t) - position;
      const float distance = glm::dot(p, p);
      if (distance < best)
      {
         best = distance;
         best_t = t;
      }
   }
   // refine by ternary search in the bracket around the best sample
   float lo = std::max(best_t - 1.0f / samples, 0.0f);
   float hi = std::min(best_t + 1.0f / samples, 1.0f);
   for (int step = 0; step < 24; ++step)
   {
      const float m0 = lo + (hi - lo) / 3.0f;
      const float m1 = hi - (hi - lo) / 3.0f;
      const glm::vec2 p0 = edge.at(m0) - position;
      const glm::vec2 p1 = edge.at(m1) - position;
      if (glm::dot(p0, p0) < glm::dot(p1, p1))
      {
         hi = m1;
      }
      else
      {
         lo = m0;
      }
   }
   return 0.5f * (lo + hi);
}
}  // namespace

int insertOnEdge(std::vector<glm::vec3>& points, int index, const glm::vec2& position)
{
   if (static_cast<int>(points.size()) >= max_list_points)
   {
      return -1;
   }
   index = std::clamp(index, 0, static_cast<int>(points.size()) - 1);
   if (const auto edge = bezierEdge(points, index))
   {
      return splitBezier(points, index, *edge, nearestOnBezier(*edge, position));
   }
   const int at = index + 1;
   points.insert(points.begin() + at, glm::vec3(position, outlinecurve::smooth));
   return at;
}

int insertHalfway(std::vector<glm::vec3>& points, int index)
{
   if (static_cast<int>(points.size()) >= max_list_points)
   {
      return -1;
   }
   index = std::clamp(index, 0, static_cast<int>(points.size()) - 1);
   if (const auto edge = bezierEdge(points, index))
   {
      return splitBezier(points, index, *edge, 0.5f);
   }
   const glm::vec2 from(points[static_cast<std::size_t>(index)]);
   const glm::vec2 to(points[static_cast<std::size_t>((index + 1) % points.size())]);
   const int at = index + 1;
   points.insert(points.begin() + at, glm::vec3(0.5f * (from + to), outlinecurve::smooth));
   return at;
}

float signedDistance(const std::vector<Piece>& pieces, const glm::vec2& x)
{
   float distance = 1e20f;
   float sign = 1.0f;
   for (const Piece& piece : pieces)
   {
      const glm::vec2 p = piece.start;
      const glm::vec2 t = piece.tangent;
      const glm::vec2 u = piece.end - p;
      const glm::vec2 w = x - p;
      const glm::vec2 n(-t.y, t.x);
      const float k = curvature(p, t, piece.end);
      const float from_start = -cross(n, w);
      const float to_end = k * cross(w, u) + cross(n, w - u);
      const bool major = glm::dot(t, u) < 0.0f;
      const bool within = major ? ((from_start >= 0.0f) || (to_end >= 0.0f)) : ((from_start >= 0.0f) && (to_end >= 0.0f));
      const float power = k * glm::dot(w, w) - 2.0f * glm::dot(w, n);
      const float to_circle = std::abs(power) / (1.0f + glm::length(k * w - n));
      distance = std::min(distance, within ? to_circle : std::min(glm::length(w), glm::length(x - piece.end)));
      const bool above_start = x.y >= p.y;
      const bool below_end = x.y < piece.end.y;
      const bool left = cross(u, w) > 0.0f;
      if ((above_start && below_end && left) || (!above_start && !below_end && !left))
      {
         sign = -sign;
      }
      // in the bulge between arc and chord (right of it for k > 0); on the chord counts as right of it, as in the
      // crossing test. A piece bulging less than its sagitta threshold is a line: rounding would flip far points.
      if ((std::abs(k) * glm::dot(u, u) > 8.0f * min_sagitta) && (k * power < 0.0f) && (left == (k < 0.0f)))
      {
         sign = -sign;
      }
   }
   return sign * distance;
}
}  // namespace outlinecurve
