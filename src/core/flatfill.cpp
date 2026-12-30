#include "core/flatfill.h"

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <limits>
#include <span>

namespace
{
using Point = glm::vec2;

constexpr size_t fewest_points = 6;
constexpr float impossible = std::numeric_limits<float>::infinity();
constexpr float quad_cost = 0.15f;     // what one more quad costs against crooked ones
constexpr float stretch_cost = 0.08f;  // a quad e times as long as wide, against corners off the right angle
constexpr float on_line = 1e-6f;       // of the distances: a point this near a line lies on it
constexpr float least_sine = 0.02f;    // of a quad's corner; flatter ones count as folded

float cross(Point a, Point b)
{
   return a.x * b.y - a.y * b.x;
}

float turnAt(Point a, Point b, Point c)
{
   return cross(b - a, c - b);
}

/// \brief the side of the line from a to b a point lies on: 1 left, -1 right, 0 on the line.
int sideOf(Point a, Point b, Point point)
{
   const float turn = turnAt(a, b, point);
   const float slack = on_line * glm::distance(a, b) * (glm::distance(a, point) + glm::distance(b, point));
   return (turn > slack) ? 1 : ((turn < -slack) ? -1 : 0);
}

bool crossesItself(const std::vector<Point>& outline)
{
   const size_t count = outline.size();
   for (size_t i = 0; i < count; ++i)
   {
      for (size_t j = i + 2; j < count; ++j)
      {
         const bool neighbours = (i == 0) && (j + 1 == count);
         if (!neighbours && linesCross(outline[i], outline[i + 1], outline[j], outline[(j + 1) % count]))
         {
            return true;
         }
      }
   }
   return false;
}

/// \brief how far a quad is from a square: 0 for a square, impossible when it is folded or flat.
float crookedness(const std::array<Point, 4>& quad)
{
   float cost = 0.f;
   for (size_t i = 0; i < 4; ++i)
   {
      const auto ahead = quad[(i + 1) % 4] - quad[i];
      const auto back = quad[(i + 3) % 4] - quad[i];
      const float size = std::sqrt(glm::dot(ahead, ahead) * glm::dot(back, back));
      if (!(cross(ahead, back) > least_sine * size))
      {
         return impossible;
      }
      const float cosine = glm::dot(ahead, back) / size;
      cost += cosine * cosine;
   }
   const float length = glm::distance(quad[0] + quad[1], quad[2] + quad[3]);
   const float width = glm::distance(quad[1] + quad[2], quad[3] + quad[0]);
   const float stretch = std::log(length / width);
   return cost + stretch_cost * stretch * stretch;
}

/// \brief splits the shape along straight cuts between its corners into triangles and four-sided pieces. Quartering those
/// (from the middle of each side to the piece's middle) leaves quads only, which meet along the cuts by themselves.
class Splitter
{
public:
   explicit Splitter(const std::vector<Point>& outline)
       : _outline(outline), _corners(outline.size() / 2), _cuts(_corners * _corners), _best(_corners * _corners)
   {
   }

   std::optional<FlatFill> fill()
   {
      findCuts();
      for (size_t span = 2; span < _corners; ++span)
      {
         for (size_t from = 0; from + span < _corners; ++from)
         {
            const bool whole = (span + 1 == _corners);
            if (whole || at(_cuts, from, from + span))
            {
               at(_best, from, from + span) = bestPiece(from, from + span);
            }
         }
      }
      if (at(_best, 0, _corners - 1).cost == impossible)
      {
         return std::nullopt;
      }
      _middles.assign(_corners * _corners, 0);
      emit(0, _corners - 1);
      return std::move(_fill);
   }

private:
   /// \brief the piece on the inner side of a cut in the cheapest split of all that lies behind the cut.
   struct Best
   {
      float cost = impossible;
      size_t second = 0;
      size_t third = 0;  //!< equal to second for a triangle
   };

   template <typename T>
   auto& at(std::vector<T>& table, size_t from, size_t to) const
   {
      return table[from * _corners + to];
   }

   Point corner(size_t i) const
   {
      return _outline[2 * i];
   }

   bool onOutline(size_t from, size_t to) const
   {
      return (to == from + 1) || ((from == 0) && (to + 1 == _corners));
   }

   /// \brief number of the outline's point between two corners next to each other.
   uint32_t between(size_t from, size_t to) const
   {
      return static_cast<uint32_t>((to == from + 1) ? 2 * from + 1 : _outline.size() - 1);
   }

   Point middle(size_t from, size_t to) const
   {
      return onOutline(from, to) ? _outline[between(from, to)] : 0.5f * (corner(from) + corner(to));
   }

   bool opensTowards(size_t i, Point target) const
   {
      const auto here = corner(i);
      const auto before = _outline[(2 * i + _outline.size() - 1) % _outline.size()];
      const auto after = _outline[2 * i + 1];
      const bool left_of_after = turnAt(here, after, target) > 0.f;
      const bool left_of_before = turnAt(before, here, target) > 0.f;
      return (turnAt(before, here, after) >= 0.f) ? (left_of_after && left_of_before) : (left_of_after || left_of_before);
   }

   bool isInside(size_t from, size_t to) const
   {
      const auto a = corner(from);
      const auto b = corner(to);
      if (!opensTowards(from, b) || !opensTowards(to, a))
      {
         return false;
      }
      const size_t count = _outline.size();
      for (size_t i = 0; i < count; ++i)
      {
         const size_t next = (i + 1) % count;
         const bool touches = (i == 2 * from) || (next == 2 * from) || (i == 2 * to) || (next == 2 * to);
         if (!touches && linesCross(a, b, _outline[i], _outline[next]))
         {
            return false;
         }
      }
      return true;
   }

   void findCuts()
   {
      for (size_t from = 0; from < _corners; ++from)
      {
         for (size_t to = from + 1; to < _corners; ++to)
         {
            const bool outline = onOutline(from, to);
            at(_cuts, from, to) = outline || isInside(from, to);
            if (to == from + 1)
            {
               at(_best, from, to).cost = 0.f;
            }
         }
      }
   }

   /// \brief the cost of the quads a piece is quartered into; its corners are in the order of the outline.
   float pieceCost(std::span<const size_t> piece) const
   {
      const size_t sides = piece.size();
      std::array<Point, 4> middles;
      Point centre(0.f);
      for (size_t i = 0; i < sides; ++i)
      {
         middles[i] = (i + 1 < sides) ? middle(piece[i], piece[i + 1]) : middle(piece[0], piece[i]);
         centre += middles[i] / static_cast<float>(sides);
      }
      float cost = 0.f;
      for (size_t i = 0; i < sides; ++i)
      {
         cost += quad_cost + crookedness({corner(piece[i]), middles[i], centre, middles[(i + sides - 1) % sides]});
      }
      return cost;
   }

   Best bestPiece(size_t from, size_t to)
   {
      Best best;
      const auto consider = [&](std::span<const size_t> piece, float behind)
      {
         if (behind >= best.cost)
         {
            return;
         }
         const float cost = behind + pieceCost(piece);
         if (cost < best.cost)
         {
            best = {cost, piece[1], piece[piece.size() - 2]};
         }
      };
      for (size_t second = from + 1; second < to; ++second)
      {
         const float first_cost = at(_best, from, second).cost;
         if (first_cost >= best.cost)
         {
            continue;
         }
         consider(std::array{from, second, to}, first_cost + at(_best, second, to).cost);
         for (size_t third = second + 1; third < to; ++third)
         {
            consider(std::array{from, second, third, to}, first_cost + at(_best, second, third).cost + at(_best, third, to).cost);
         }
      }
      return best;
   }

   uint32_t addPoint(Point point)
   {
      _fill.points.push_back(point);
      return static_cast<uint32_t>(_outline.size() + _fill.points.size() - 1);
   }

   uint32_t middleNumber(size_t from, size_t to)
   {
      if (onOutline(from, to))
      {
         return between(from, to);
      }
      auto& number = at(_middles, from, to);  // 0 is a corner of the outline, so it stands for none yet
      if (number == 0)
      {
         number = addPoint(middle(from, to));
      }
      return number;
   }

   void emit(size_t from, size_t to)
   {
      if (to == from + 1)
      {
         return;
      }
      const auto best = at(_best, from, to);
      std::vector<size_t> piece{from, best.second};
      if (best.third != best.second)
      {
         piece.push_back(best.third);
      }
      piece.push_back(to);
      const size_t sides = piece.size();
      std::vector<uint32_t> middles;
      Point centre(0.f);
      for (size_t i = 0; i < sides; ++i)
      {
         const size_t low = (i + 1 < sides) ? piece[i] : from;
         const size_t high = (i + 1 < sides) ? piece[i + 1] : to;
         middles.push_back(middleNumber(low, high));
         centre += middle(low, high) / static_cast<float>(sides);
      }
      const auto centre_number = addPoint(centre);
      for (size_t i = 0; i < sides; ++i)
      {
         _fill.quads.push_back({static_cast<uint32_t>(2 * piece[i]), middles[i], centre_number, middles[(i + sides - 1) % sides]});
      }
      for (size_t i = 0; i + 1 < sides; ++i)
      {
         emit(piece[i], piece[i + 1]);
      }
   }

   const std::vector<Point>& _outline;
   size_t _corners;
   std::vector<char> _cuts;
   std::vector<Best> _best;
   std::vector<uint32_t> _middles;
   FlatFill _fill;
};
}  // namespace

bool linesCross(Point a, Point b, Point c, Point d)
{
   const int c_side = sideOf(a, b, c);
   const int d_side = sideOf(a, b, d);
   if ((c_side == 0) && (d_side == 0))
   {
      const auto along = b - a;
      const float first = glm::dot(c - a, along);
      const float second = glm::dot(d - a, along);
      return (std::max(first, second) >= 0.f) && (std::min(first, second) <= glm::dot(along, along));
   }
   return (c_side * d_side <= 0) && (sideOf(c, d, a) * sideOf(c, d, b) <= 0);
}

std::optional<FlatFill> fillWithQuads(const std::vector<glm::vec2>& outline)
{
   const size_t count = outline.size();
   if ((count < fewest_points) || (count > most_fill_points) || (count % 2 != 0) || crossesItself(outline))
   {
      return std::nullopt;
   }
   return Splitter(outline).fill();
}
