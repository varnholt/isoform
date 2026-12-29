#include "core/partbuilder.h"

#include <algorithm>
#include <array>
#include <map>

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;
constexpr int rows_per_turn = 4;  // foot, crest, crest, foot of the ridge
}  // namespace

float hexagonRadius(float flats, float angle)
{
   const float sixth = tau / 6.f;
   const float within = angle - sixth * std::floor(angle / sixth);
   return 0.5f * flats / std::cos(within - 0.5f * sixth);
}

Ring PartBuilder::hexagon(float flats, float z)
{
   return shapedRing([flats](float angle) { return hexagonRadius(flats, angle); }, [z](float) { return z; });
}

Ring PartBuilder::chamferedHexagon(float flats, float radius, float z, float side)
{
   const auto outline = [flats](float angle) { return hexagonRadius(flats, angle); };
   return shapedRing(outline, [&](float angle) { return z - side * (outline(angle) - radius) * std::numbers::inv_sqrt3_v<float>; });
}

void PartBuilder::cap(const Ring& rim, bool bottom)
{
   const int side = _segments / 6;
   const auto count = static_cast<float>(side);
   const float z = _mesh.positions[rim.front()].z;
   std::map<std::pair<int, int>, uint32_t> spokes;  // vertices two patches share: (spoke, distance from the middle)
   const auto middle = vertex(0.f, 0.f, z);
   for (int patch = 0; patch < 3; ++patch)
   {
      std::vector<uint32_t> grid(static_cast<size_t>((side + 1) * (side + 1)));
      const auto at = [&](int a, int b) -> uint32_t& { return grid[static_cast<size_t>(b * (side + 1) + a)]; };
      const auto spoke = [&](int number, int distance)
      {
         const auto key = std::make_pair(number % 3, distance);
         const auto found = spokes.find(key);
         if (found != spokes.end())
         {
            return found->second;
         }
         const auto corner = _mesh.positions[rim[static_cast<size_t>(key.first * 2 * side)]];
         const auto index = add(glm::mix(glm::vec3(0, 0, z), corner, static_cast<float>(distance) / count));
         spokes.emplace(key, index);
         return index;
      };
      const int first = 2 * patch * side;
      for (int b = 0; b <= side; ++b)
      {
         for (int a = 0; a <= side; ++a)
         {
            if ((a == 0) && (b == 0))
            {
               at(a, b) = middle;
            }
            else if (a == side)
            {
               at(a, b) = rim[static_cast<size_t>((first + b) % _segments)];
            }
            else if (b == side)
            {
               at(a, b) = rim[static_cast<size_t>((first + 2 * side - a) % _segments)];
            }
            else if (b == 0)
            {
               at(a, b) = spoke(patch, a);
            }
            else if (a == 0)
            {
               at(a, b) = spoke(patch + 1, b);
            }
            else
            {
               // how far out, and where along the rim, both as on a regular hexagon
               const auto reach = static_cast<float>(std::max(a, b));
               const float along = (a >= b) ? static_cast<float>(b) / reach : 2.f - static_cast<float>(a) / reach;
               const float position = static_cast<float>(first) + along * count;
               const auto from = static_cast<size_t>(position);
               const auto rim_point = glm::mix(
                  _mesh.positions[rim[from % rim.size()]], _mesh.positions[rim[(from + 1) % rim.size()]], position - std::floor(position)
               );
               at(a, b) = add(glm::mix(glm::vec3(0, 0, z), rim_point, reach / count));
            }
         }
      }
      for (int b = 0; b < side; ++b)
      {
         for (int a = 0; a < side; ++a)
         {
            face(at(a, b), at(a + 1, b), at(a + 1, b + 1), at(a, b + 1), bottom);
         }
      }
   }
}

void PartBuilder::roundCap(const Ring& rim, float radius, bool bottom)
{
   const float z = _mesh.positions[rim.front()].z;
   const float corner = 0.8f * radius;
   const float flats = corner * std::numbers::sqrt3_v<float>;
   const auto inner = shapedRing([&](float angle) { return 0.5f * (corner + hexagonRadius(flats, angle)); }, [z](float) { return z; });
   cap(inner, bottom);
   if (bottom)
   {
      bridge(inner, rim);
   }
   else
   {
      bridge(rim, inner);
   }
}

void PartBuilder::domeCap(const Ring& rim, float radius, float middle)
{
   const auto first = _mesh.positions.size();
   roundCap(rim, this->radius(rim), false);
   for (auto i = first; i < _mesh.positions.size(); ++i)
   {
      auto& position = _mesh.positions[i];
      position.z = middle + std::sqrt(radius * radius - glm::dot(glm::vec2(position), glm::vec2(position)));
   }
}

void PartBuilder::thread(const Thread& thread, bool inside)
{
   constexpr std::array<float, rows_per_turn> heights{0.125f, 0.4375f, 0.5625f, 0.875f};
   const int columns = _segments - rows_per_turn;
   const int rows = rows_per_turn * thread.turns;
   std::vector<uint32_t> grid;
   for (int row = 0; row < rows; ++row)
   {
      const auto turn = static_cast<float>(row / rows_per_turn);
      const int part = row % rows_per_turn;
      for (int column = 0; column < columns; ++column)
      {
         // half a ring step after the rings' first vertex, so no corner of the step runs straight on into a ring
         const float around = static_cast<float>(column) / static_cast<float>(columns) + 0.5f / static_cast<float>(_segments);
         const float along = turn + around;
         const bool crest = (part == 1) || (part == 2);
         const float fade =
            crest ? glm::smoothstep(0.f, 0.4f, along) * glm::smoothstep(0.f, 0.4f, static_cast<float>(thread.turns) - along) : 0.f;
         const float height = thread.start + thread.pitch * (along + heights[static_cast<size_t>(part)]);
         grid.push_back(vertex(glm::mix(thread.base, thread.ridge, fade), tau * around, height));
      }
   }
   const auto at = [&](int column, int row) { return grid[static_cast<size_t>(row * columns + column)]; };
   for (int row = 0; row + 1 < rows; ++row)
   {
      for (int column = 0; column + 1 < columns; ++column)
      {
         face(at(column, row), at(column + 1, row), at(column + 1, row + 1), at(column, row + 1), inside);
      }
      if (row + rows_per_turn + 1 < rows)
      {
         face(at(columns - 1, row), at(0, row + rows_per_turn), at(0, row + rows_per_turn + 1), at(columns - 1, row + 1), inside);
      }
   }
   Ring lower;
   Ring upper;
   for (int column = 0; column < columns; ++column)
   {
      lower.push_back(at(column, 0));
      upper.push_back(at(column, rows - 1));
   }
   for (int step = 0; step < rows_per_turn; ++step)
   {
      lower.push_back(at(0, rows_per_turn - step));
      upper.push_back(at(columns - 1, rows - 2 - step));
   }
   // The open side of the step is left of the seam at the lower end and right of it at the upper end, so the ring
   // vertices that join the step edges lie on that side.
   const Ring upper_end = turned(upper, -rows_per_turn - 1);
   bridge(_last, inside ? upper_end : lower);
   _last = inside ? lower : upper_end;
}

void PartBuilder::face(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool flipped)
{
   _mesh.faces.push_back(flipped ? PolygonFace{{a, d, c, b}} : PolygonFace{{a, b, c, d}});
}

Ring PartBuilder::turned(const Ring& ring, int by)
{
   Ring result(ring.size());
   const auto count = static_cast<int>(ring.size());
   for (int i = 0; i < count; ++i)
   {
      result[static_cast<size_t>(i)] = ring[static_cast<size_t>((i + by + count) % count)];
   }
   return result;
}

void PartBuilder::bridge(const Ring& from, const Ring& next)
{
   for (size_t i = 0; i < from.size(); ++i)
   {
      const size_t j = (i + 1) % from.size();
      face(from[i], from[j], next[j], next[i], false);
   }
}
