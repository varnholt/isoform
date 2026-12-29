#include "core/partbuilder.h"

#include <algorithm>
#include <array>
#include <limits>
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
   // the vertices stay on the rim's own spokes, wherever its first vertex lies
   const auto inner = placedRing(
      [&](int i)
      {
         const float angle = tau * static_cast<float>(i) / static_cast<float>(_segments);
         const auto out = glm::normalize(glm::vec2(_mesh.positions[rim[static_cast<size_t>(i)]]));
         return glm::vec3(0.5f * (corner + hexagonRadius(flats, angle)) * out, z);
      }
   );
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

void PartBuilder::knurl(const Knurl& ridge, float core, float low, float high, float lean_from, float lean_to, int rows)
{
   const auto ring = [&](auto radius_at, auto height_at)
   {
      return placedRing(
         [&](int i)
         {
            const float angle = tau * static_cast<float>(i) / static_cast<float>(_segments);
            const float z = height_at(angle);
            const float turned = angle + glm::mix(lean_from, lean_to, (z - low) / (high - low));
            return glm::vec3(radius_at(angle) * std::cos(turned), radius_at(angle) * std::sin(turned), z);
         }
      );
   };
   const auto ridges = [&](float angle) { return ridge.at(angle); };
   const auto round = [core](float) { return core; };
   if (std::abs(radius(_last) - core) + std::abs(_mesh.positions[_last.front()].z - low) > 1e-5f)
   {
      to(ring(round, [low](float) { return low; }));
   }
   for (int row = 0; row <= rows; ++row)
   {
      const float share = static_cast<float>(row) / static_cast<float>(rows);
      to(ring(
         ridges,
         [&](float angle)
         {
            const float chamfer = ridge.at(angle) - core;
            return glm::mix(low + chamfer, high - chamfer, share);
         }
      ));
   }
   to(ring(round, [high](float) { return high; }));
}

void PartBuilder::gridCap(const Ring& rim, int across, bool bottom)
{
   const int along = _segments / 2 - across;
   std::vector<uint32_t> grid(static_cast<size_t>((across + 1) * (along + 1)));
   const auto at = [&](int a, int b) -> uint32_t& { return grid[static_cast<size_t>(b * (across + 1) + a)]; };
   const auto edge = [&](int i) { return rim[static_cast<size_t>(i % _segments)]; };
   for (int a = 0; a <= across; ++a)
   {
      at(a, 0) = edge(a);
      at(a, along) = edge(2 * across + along - a);
   }
   for (int b = 0; b <= along; ++b)
   {
      at(across, b) = edge(across + b);
      at(0, b) = edge(2 * _segments - b);
   }
   const auto point = [&](int a, int b) { return _mesh.positions[at(a, b)]; };
   for (int b = 1; b < along; ++b)
   {
      const float v = static_cast<float>(b) / static_cast<float>(along);
      for (int a = 1; a < across; ++a)
      {
         // the sides are blended into each other (a Coons patch)
         const float u = static_cast<float>(a) / static_cast<float>(across);
         const auto rows = glm::mix(point(a, 0), point(a, along), v);
         const auto columns = glm::mix(point(0, b), point(across, b), u);
         const auto corners = glm::mix(glm::mix(point(0, 0), point(across, 0), u), glm::mix(point(0, along), point(across, along), u), v);
         at(a, b) = add(rows + columns - corners);
      }
   }
   for (int b = 0; b < along; ++b)
   {
      for (int a = 0; a < across; ++a)
      {
         face(at(a, b), at(a + 1, b), at(a + 1, b + 1), at(a, b + 1), bottom);
      }
   }
}

void PartBuilder::roundGridCap(const Ring& rim, int across, bool bottom)
{
   const int half = _segments / 2;
   const std::array<int, 5> corners{0, across, half, half + across, _segments};
   const auto onRim = [&](int i) { return _mesh.positions[rim[static_cast<size_t>(i % _segments)]]; };
   const float z = onRim(0).z;
   const auto inner = placedRing(
      [&](int i)
      {
         const auto next = std::ranges::upper_bound(corners, i);
         const auto before = next - 1;
         const float share = static_cast<float>(i - *before) / static_cast<float>(*next - *before);
         const auto straight = glm::mix(onRim(*before), onRim(*next), share);
         return glm::vec3(0.4f * glm::vec2(straight + onRim(i)), z);
      }
   );
   gridCap(inner, across, bottom);
   if (bottom)
   {
      bridge(inner, rim);
   }
   else
   {
      bridge(rim, inner);
   }
}

void PartBuilder::changeTo(const Ring& ring)
{
   const bool finer = ring.size() > _last.size();
   const Ring fine = finer ? ring : _last;
   const Ring coarse = finer ? _last : ring;
   for (size_t i = 0; i < coarse.size(); ++i)
   {
      // three edges on one side and one on the other: two vertices in between make four quads
      const auto left = coarse[i];
      const auto right = coarse[(i + 1) % coarse.size()];
      const std::array<uint32_t, 4> row{fine[3 * i], fine[3 * i + 1], fine[3 * i + 2], fine[(3 * i + 3) % fine.size()]};
      const auto between = [&](size_t k)
      {
         const auto across = glm::mix(_mesh.positions[left], _mesh.positions[right], static_cast<float>(k) / 3.f);
         return add(glm::mix(_mesh.positions[row[k]], across, 0.5f));
      };
      const auto first = between(1);
      const auto second = between(2);
      face(row[0], row[1], first, left, finer);
      face(row[1], row[2], second, first, finer);
      face(row[2], row[3], right, second, finer);
      face(left, first, second, right, finer);
   }
   _last = ring;
}

void PartBuilder::along(const std::vector<glm::vec2>& outline)
{
   constexpr float same = 1e-5f;
   for (const auto& point : outline)
   {
      const auto& last = _mesh.positions[_last.front()];
      if (glm::distance(glm::vec2(glm::length(glm::vec2(last)), last.z), point) > same)
      {
         to(ring(point.x, point.y));
      }
   }
}

void PartBuilder::loop(const std::vector<glm::vec2>& outline)
{
   const auto first = ring(outline.front().x, outline.front().y);
   start(first);
   along(outline);
   to(first);
}

void PartBuilder::dropUnused()
{
   constexpr auto unused = std::numeric_limits<uint32_t>::max();
   std::vector<uint32_t> places(_mesh.positions.size(), unused);
   std::vector<glm::vec3> kept;
   for (auto& face : _mesh.faces)
   {
      for (auto& corner : face.corners)
      {
         auto& place = places[corner];
         if (place == unused)
         {
            place = static_cast<uint32_t>(kept.size());
            kept.push_back(_mesh.positions[corner]);
         }
         corner = place;
      }
   }
   _mesh.positions = std::move(kept);
}

void PartBuilder::append(const PolygonMesh& other)
{
   const auto offset = static_cast<uint32_t>(_mesh.positions.size());
   _mesh.positions.insert(_mesh.positions.end(), other.positions.begin(), other.positions.end());
   for (auto face : other.faces)
   {
      for (auto& corner : face.corners)
      {
         corner += offset;
      }
      _mesh.faces.push_back(face);
   }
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
