#include "core/drawnplate.h"

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <numbers>
#include <vector>

#include "core/flatfill.h"
#include "core/outlinecurve.h"
#include "core/partbuilder.h"

namespace
{
using Point = glm::vec2;

constexpr float full_turn = 2.f * std::numbers::pi_v<float>;
constexpr float bent = 1e-3f;          // radians; a piece that turns less is straight
constexpr float smooth_joint = 0.26f;  // radians; pieces that meet at less belong to one curve
constexpr float curve_joint = 5e-3f;   // radians; straight pieces that meet at more draw a curve in short steps
constexpr float tight_bend = 1.2f;     // times the bevel: a tighter bend keeps a fifth of the bevel as its inner radius
constexpr float least_gap = 0.35f;     // of the usual spacing, between points on a straight side

float cross(Point a, Point b)
{
   return a.x * b.y - a.y * b.x;
}

float angleBetween(Point a, Point b)
{
   return std::atan2(cross(a, b), glm::dot(a, b));
}

Point leftOf(Point direction)
{
   return {-direction.y, direction.x};
}

/// \brief a straight side or a whole curve of the outline, from one joint to the next.
struct Stretch
{
   std::vector<outlinecurve::Piece> pieces;
   bool curved = false;
};

/// \brief a corner of the mesh on the outline and the one beside it where the bevel meets the top.
struct RimPoint
{
   Point outer;
   Point inner;
};

Point leaving(const outlinecurve::Piece& piece)
{
   const auto chord = glm::normalize(piece.end - piece.start);
   return 2.f * glm::dot(piece.tangent, chord) * chord - piece.tangent;
}

float turnOf(const outlinecurve::Piece& piece)
{
   return 2.f * angleBetween(piece.tangent, piece.end - piece.start);
}

float lengthOf(const outlinecurve::Piece& piece)
{
   const float half = 0.5f * turnOf(piece);
   const float chord = glm::distance(piece.start, piece.end);
   return (std::abs(half) < bent) ? chord : chord * half / std::sin(half);
}

float signedArea(const std::vector<Point>& points)
{
   float area = 0.f;
   for (size_t i = 0; i < points.size(); ++i)
   {
      area += 0.5f * cross(points[i], points[(i + 1) % points.size()]);
   }
   return area;
}

std::vector<Point> sampled(const std::vector<outlinecurve::Piece>& pieces)
{
   constexpr float step = 0.2f;
   std::vector<Point> points;
   for (const auto& piece : pieces)
   {
      const auto samples = outlinecurve::sample(piece, step);
      points.insert(points.end(), samples.begin(), samples.end() - 1);
   }
   return points;
}

std::vector<outlinecurve::Piece> counterClockwisePieces(std::vector<glm::vec3> points)
{
   auto pieces = outlinecurve::pieces(points);
   if (signedArea(sampled(pieces)) < 0.f)
   {
      std::ranges::reverse(points);
      pieces = outlinecurve::pieces(points);
   }
   return pieces;
}

std::vector<Stretch> stretchesOf(const std::vector<outlinecurve::Piece>& pieces)
{
   const size_t count = pieces.size();
   std::vector<float> joints;  // the turn before each piece
   for (size_t i = 0; i < count; ++i)
   {
      joints.push_back(std::abs(angleBetween(leaving(pieces[(i + count - 1) % count]), pieces[i].tangent)));
   }
   const auto drawsCurve = [&](float joint) { return (joint > curve_joint) && (joint < smooth_joint); };
   const auto isCurved = [&](size_t i)
   { return (std::abs(turnOf(pieces[i])) > bent) || drawsCurve(joints[i]) || drawsCurve(joints[(i + 1) % count]); };
   const auto goesOn = [&](size_t i)
   {
      const bool curved = isCurved(i);
      return (curved == isCurved((i + count - 1) % count)) && (joints[i] < (curved ? smooth_joint : curve_joint));
   };
   size_t first = 0;
   while ((first < count) && goesOn(first))
   {
      ++first;
   }
   std::vector<Stretch> stretches;
   for (size_t k = 0; k < count; ++k)
   {
      const size_t i = (first + k) % count;
      if ((k == 0) || !goesOn(i))
      {
         stretches.push_back({{}, isCurved(i)});
      }
      stretches.back().pieces.push_back(pieces[i]);
   }
   return stretches;
}

/// \brief lays the rim's points along the outline. Each stretch gets an even number of steps, so its ends are among the
/// points where fillWithQuads() may split the plate.
class Rim
{
public:
   Rim(const std::vector<outlinecurve::Piece>& pieces, float bevel, int segments)
       : _stretches(stretchesOf(pieces)), _bevel(bevel), _segments(segments)
   {
      const auto points = sampled(pieces);
      float around = 0.f;
      for (const auto& piece : pieces)
      {
         around += lengthOf(piece);
      }
      _spacing = 4.f * signedArea(points) / around;  // the width of a long plate
      _polygon = points;
   }

   std::vector<RimPoint> points()
   {
      const size_t count = _stretches.size();
      std::vector<std::vector<RimPoint>> parts;
      for (size_t i = 0; i < count; ++i)
      {
         parts.push_back(
            _stretches[i].curved ? curvePoints(_stretches[i]) : std::vector<RimPoint>{{_stretches[i].pieces.front().start, {}}}
         );
         parts.back().front().inner = innerCorner(i);
      }
      for (size_t i = 0; i < count; ++i)
      {
         if (_stretches[i].curved)
         {
            roundTightBend(i, parts[i], parts[(i + 1) % count].front());
         }
      }
      std::vector<RimPoint> rim;
      for (size_t i = 0; i < count; ++i)
      {
         if (!_stretches[i].curved)
         {
            addSidePoints(parts[i], parts[(i + 1) % count].front());
         }
         rim.insert(rim.end(), parts[i].begin(), parts[i].end());
      }
      return rim;
   }

private:
   const Stretch& before(size_t i) const
   {
      return _stretches[(i + _stretches.size() - 1) % _stretches.size()];
   }

   float turnBefore(size_t i) const
   {
      return angleBetween(leaving(before(i).pieces.back()), _stretches[i].pieces.front().tangent);
   }

   /// \brief the point `bevel` inside the joint where a stretch begins: the crossing of both sides moved inwards, or in a
   /// bay's corner, which the bevel goes round, the middle of the round.
   Point innerCorner(size_t i) const
   {
      const auto normal = leftOf(leaving(before(i).pieces.back())) + leftOf(_stretches[i].pieces.front().tangent);
      const float size = glm::length(normal);
      const float reach = (turnBefore(i) > 0.f) ? 2.f / size : 1.f;
      return _stretches[i].pieces.front().start + _bevel * reach * normal / size;
   }

   std::vector<RimPoint> curvePoints(const Stretch& stretch) const
   {
      const auto& pieces = stretch.pieces;
      // the share of the steps each piece takes: by how much it turns, and by its length where it hardly does
      std::vector<float> ends;
      std::vector<Point> tangents{pieces.front().tangent};  // at the joints, in the middle of a small turn
      float total = 0.f;
      for (size_t i = 0; i < pieces.size(); ++i)
      {
         float turn = std::abs(turnOf(pieces[i]));
         const auto last = leaving(pieces[i]);
         if (i + 1 < pieces.size())
         {
            tangents.push_back(glm::normalize(last + pieces[i + 1].tangent));
            turn += 0.5f * std::abs(angleBetween(last, pieces[i + 1].tangent));
         }
         else
         {
            tangents.push_back(last);
         }
         if (i > 0)
         {
            turn += 0.5f * std::abs(angleBetween(leaving(pieces[i - 1]), pieces[i].tangent));
         }
         total += turn * static_cast<float>(_segments) / full_turn + lengthOf(pieces[i]) / _spacing;
         ends.push_back(total);
      }
      const int steps = 2 * std::max(1, static_cast<int>(std::lround(0.5f * total)));
      std::vector<RimPoint> points;
      size_t i = 0;
      for (int step = 0; step < steps; ++step)
      {
         const float wanted = total * static_cast<float>(step) / static_cast<float>(steps);
         while ((i + 1 < ends.size()) && (ends[i] <= wanted))
         {
            ++i;
         }
         const float start = (i > 0) ? ends[i - 1] : 0.f;
         const float along = (wanted - start) / (ends[i] - start);
         const float angle = along * angleBetween(tangents[i], tangents[i + 1]);
         const Point tangent = tangents[i] * std::cos(angle) + leftOf(tangents[i]) * std::sin(angle);
         const Point outer = pointOn(pieces[i], along);
         points.push_back({outer, outer + _bevel * leftOf(tangent)});
      }
      return points;
   }

   static Point pointOn(const outlinecurve::Piece& piece, float along)
   {
      const float turn = turnOf(piece);
      if (std::abs(turn) < bent)
      {
         return glm::mix(piece.start, piece.end, along);
      }
      const float radius = lengthOf(piece) / turn;
      return piece.start + radius * (piece.tangent * std::sin(along * turn) + leftOf(piece.tangent) * (1.f - std::cos(along * turn)));
   }

   /// \brief a bend tighter than the bevel ends in a corner at the top; a small round there keeps the bevel's quads open.
   void roundTightBend(size_t i, std::vector<RimPoint>& points, RimPoint& next) const
   {
      const auto& pieces = _stretches[i].pieces;
      const auto& after = _stretches[(i + 1) % _stretches.size()];
      const float turn = turnOf(pieces.front());
      const float radius = lengthOf(pieces.front()) / turn;
      if ((pieces.size() > 1) || (turn < 0.f) || (radius >= tight_bend * _bevel) || before(i).curved || after.curved)
      {
         return;
      }
      const auto tangent = pieces.front().tangent;
      const Point corner = pieces.front().start + tangent * radius * std::tan(0.5f * turn);
      const Point middle = pieces.front().start + leftOf(tangent) * radius;
      const Point moved = corner + (middle - corner) * (tight_bend * _bevel / radius);
      const float kept = (tight_bend - 1.f) * _bevel / radius;
      for (auto& point : points)
      {
         point.inner = moved + (point.outer - middle) * kept;
      }
      next.inner = moved + (next.outer - middle) * kept;
   }

   bool seesAcross(Point from, Point to) const
   {
      constexpr float clear = 1e-3f;  // of the way, so the ends may lie on the outline
      const Point a = glm::mix(from, to, clear);
      const Point b = glm::mix(from, to, 1.f - clear);
      for (size_t i = 0; i < _polygon.size(); ++i)
      {
         if (linesCross(a, b, _polygon[i], _polygon[(i + 1) % _polygon.size()]))
         {
            return false;
         }
      }
      return true;
   }

   /// \brief the corners of the outline that point into the plate, and the ends of its hollow bends.
   std::vector<Point> bayCorners() const
   {
      std::vector<Point> corners;
      for (size_t i = 0; i < _stretches.size(); ++i)
      {
         const auto isHollow = [](const Stretch& stretch) { return stretch.curved && (turnOf(stretch.pieces.front()) < 0.f); };
         if ((turnBefore(i) < -smooth_joint) || isHollow(_stretches[i]) || isHollow(before(i)))
         {
            corners.push_back(_stretches[i].pieces.front().start);
         }
      }
      return corners;
   }

   /// \brief where a straight side is divided: across from the corners of bays first, so cuts from there run straight.
   std::vector<float> divisions(Point from, Point to) const
   {
      const float length = glm::distance(from, to);
      const Point along = (to - from) / length;
      const float gap = least_gap * _spacing;
      std::vector<float> places{0.f, length};
      for (const Point corner : bayCorners())
      {
         const float place = glm::dot(corner - from, along);
         const bool apart = std::ranges::all_of(places, [&](float other) { return std::abs(other - place) > gap; });
         const bool faces = (place > 0.f) && (place < length) && (cross(along, corner - from) > 0.f);
         if (faces && apart && seesAcross(corner, from + place * along))
         {
            places.push_back(place);
         }
      }
      std::ranges::sort(places);
      std::vector<float> result;
      for (size_t i = 0; i + 1 < places.size(); ++i)
      {
         const float part = places[i + 1] - places[i];
         const int steps = 2 * std::max(1, static_cast<int>(std::lround(part / _spacing)));
         for (int step = 0; step < steps; ++step)
         {
            result.push_back((places[i] + part * static_cast<float>(step) / static_cast<float>(steps)) / length);
         }
      }
      return result;
   }

   void addSidePoints(std::vector<RimPoint>& points, const RimPoint& next) const
   {
      const auto start = points.front();
      for (const float share : divisions(start.outer, next.outer))
      {
         if (share > 0.f)
         {
            points.push_back({glm::mix(start.outer, next.outer, share), glm::mix(start.inner, next.inner, share)});
         }
      }
   }

   std::vector<Stretch> _stretches;
   std::vector<Point> _polygon;
   float _bevel;
   float _spacing = 1.f;
   int _segments;
};

/// \brief returns true if the rim keeps its direction all the way round, so the bevel folds nowhere.
bool isOpen(const std::vector<RimPoint>& rim)
{
   for (size_t i = 0; i < rim.size(); ++i)
   {
      const auto& next = rim[(i + 1) % rim.size()];
      if (!(glm::dot(next.outer - rim[i].outer, next.inner - rim[i].inner) > 0.f))
      {
         return false;
      }
   }
   return true;
}

bool closeRing(PartBuilder& builder, const Ring& ring, float z, bool bottom)
{
   std::vector<Point> outline;
   for (const auto number : ring)
   {
      outline.emplace_back(builder.positions()[number]);
   }
   const auto fill = fillWithQuads(outline);
   if (!fill)
   {
      return false;
   }
   Ring numbers = ring;
   for (const auto& point : fill->points)
   {
      numbers.push_back(builder.add({point, z}));
   }
   for (const auto& [a, b, c, d] : fill->quads)
   {
      builder.face(numbers[a], numbers[b], numbers[c], numbers[d], bottom);
   }
   return true;
}
}  // namespace

float drawnPlateRadius(const NodeInstance& shape)
{
   constexpr float least_turn = 0.35f;  // radians; a flatter bend does not read as round
   float radius = 0.f;
   for (const auto& piece : outlinecurve::pieces(shape.points))
   {
      const float turn = std::abs(turnOf(piece));
      if (turn > least_turn)
      {
         radius = std::max(radius, std::abs(lengthOf(piece)) / turn);
      }
   }
   return radius;
}

std::optional<PolygonMesh> drawnPlateMesh(const NodeInstance& shape, int segments)
{
   if (shape.values.size() < 3)
   {
      return std::nullopt;
   }
   const float height = shape.values[1].x;
   const float bevel = std::min(shape.values[2].x, 0.9f * height);
   const auto pieces = counterClockwisePieces(shape.points);
   if (pieces.size() < 3)
   {
      return std::nullopt;
   }
   constexpr int fewest_segments = 8;
   auto rim = Rim(pieces, bevel, segments).points();
   while ((rim.size() > most_fill_points) && (segments > fewest_segments))
   {
      segments = std::max(segments - fewest_segments, fewest_segments);
      rim = Rim(pieces, bevel, segments).points();
   }
   if (!isOpen(rim))
   {
      return std::nullopt;
   }
   PartBuilder builder(static_cast<int>(rim.size()));
   const auto outer = [&](float z) { return builder.placedRing([&](int i) { return glm::vec3(rim[static_cast<size_t>(i)].outer, z); }); };
   const auto bottom = outer(0.f);
   builder.start(bottom);
   builder.to(outer(height - bevel));
   if (bevel > 0.f)
   {
      builder.to(builder.placedRing([&](int i) { return glm::vec3(rim[static_cast<size_t>(i)].inner, height); }));
   }
   if (!closeRing(builder, bottom, 0.f, true) || !closeRing(builder, builder.last(), height, false))
   {
      return std::nullopt;
   }
   return builder.take();
}
