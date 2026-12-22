#include "core/outlinecurve.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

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
