#include "core/sectionmesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <utility>

#include "core/partvalues.h"

namespace
{
/// \brief gives every point a number; points closer than the tolerance share one.
class PointNumbers
{
public:
   explicit PointNumbers(float tolerance) : _tolerance(tolerance)
   {
   }

   uint32_t of(glm::vec2 point)
   {
      const glm::ivec2 cell(glm::floor(point / _tolerance));
      for (int y = -1; y <= 1; ++y)
      {
         for (int x = -1; x <= 1; ++x)
         {
            const auto found = _cells.find({cell.x + x, cell.y + y});
            if (found != _cells.end())
            {
               return found->second;
            }
         }
      }
      const auto number = static_cast<uint32_t>(_points.size());
      _cells.emplace(std::make_pair(cell.x, cell.y), number);
      _points.push_back(point);
      return number;
   }

   const std::vector<glm::vec2>& points() const
   {
      return _points;
   }

private:
   float _tolerance;
   std::map<std::pair<int, int>, uint32_t> _cells;
   std::vector<glm::vec2> _points;
};

float cross(glm::vec2 a, glm::vec2 b)
{
   return a.x * b.y - a.y * b.x;
}
}  // namespace

void SectionMesh::between(const Points& from, const Points& to, int rows)
{
   const auto at = [&](size_t i, int row) { return glm::mix(from[i], to[i], static_cast<float>(row) / static_cast<float>(rows)); };
   for (int row = 0; row < rows; ++row)
   {
      for (size_t i = 0; i + 1 < from.size(); ++i)
      {
         _quads.push_back({at(i, row), at(i + 1, row), at(i + 1, row + 1), at(i, row + 1)});
      }
   }
}

template <typename Mirror>
void SectionMesh::addMirrored(Mirror mirror)
{
   const auto count = _quads.size();
   for (size_t i = 0; i < count; ++i)
   {
      auto quad = _quads[i];
      std::ranges::transform(quad, quad.begin(), mirror);
      _quads.push_back(quad);
   }
}

void SectionMesh::mirrorX()
{
   addMirrored([](glm::vec2 point) { return glm::vec2(-point.x, point.y); });
}

void SectionMesh::mirrorY()
{
   addMirrored([](glm::vec2 point) { return glm::vec2(point.x, -point.y); });
}

void SectionMesh::mirrorDiagonal()
{
   addMirrored([](glm::vec2 point) { return glm::vec2(point.y, point.x); });
}

void SectionMesh::add(const SectionMesh& other, glm::vec2 offset)
{
   for (auto quad : other._quads)
   {
      for (auto& point : quad)
      {
         point += offset;
      }
      _quads.push_back(quad);
   }
}

PolygonMesh SectionMesh::extruded(float height, int rows) const
{
   float extent = 0.f;
   for (const auto& quad : _quads)
   {
      for (const auto& point : quad)
      {
         extent = std::max({extent, std::abs(point.x), std::abs(point.y)});
      }
   }
   PointNumbers numbers(2e-5f * extent);
   std::vector<std::array<uint32_t, 4>> faces;
   std::set<std::pair<uint32_t, uint32_t>> edges;
   for (auto quad : _quads)
   {
      if (cross(quad[2] - quad[0], quad[3] - quad[1]) < 0.f)
      {
         std::swap(quad[1], quad[3]);
      }
      auto& face = faces.emplace_back();
      std::ranges::transform(quad, face.begin(), [&](glm::vec2 point) { return numbers.of(point); });
      for (size_t i = 0; i < 4; ++i)
      {
         edges.emplace(face[i], face[(i + 1) % 4]);
      }
   }
   std::erase_if(edges, [all = edges](const auto& edge) { return all.contains({edge.second, edge.first}); });

   PolygonMesh mesh;
   const auto count = static_cast<uint32_t>(numbers.points().size());
   const auto addLevel = [&](float z)
   {
      for (const auto& point : numbers.points())
      {
         mesh.positions.emplace_back(point, z);
      }
   };
   addLevel(0.f);
   addLevel(height);
   for (const auto& [a, b, c, d] : faces)
   {
      mesh.faces.push_back({{a, d, c, b}});
      mesh.faces.push_back({{a + count, b + count, c + count, d + count}});
   }
   // the rows in between have vertices on the outline only
   std::map<uint32_t, uint32_t> below;
   for (const auto& edge : edges)
   {
      below.emplace(edge.first, edge.first);
   }
   for (int row = 1; row <= rows; ++row)
   {
      auto above = below;
      for (auto& [point, vertex] : above)
      {
         vertex = point + count;
         if (row < rows)
         {
            vertex = static_cast<uint32_t>(mesh.positions.size());
            mesh.positions.emplace_back(numbers.points()[point], height * static_cast<float>(row) / static_cast<float>(rows));
         }
      }
      for (const auto& [from, to] : edges)
      {
         mesh.faces.push_back({{below.at(from), below.at(to), above.at(to), above.at(from)}});
      }
      below = std::move(above);
   }
   return mesh;
}

SectionMesh::Points lineOf(glm::vec2 from, glm::vec2 to, int count)
{
   SectionMesh::Points points;
   for (int i = 0; i <= count; ++i)
   {
      points.push_back(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(count)));
   }
   return points;
}

SectionMesh::Points arcOf(glm::vec2 centre, float radius, float from, float to, int count)
{
   SectionMesh::Points points;
   for (int i = 0; i <= count; ++i)
   {
      points.push_back(centre + radius * onCircle(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(count))));
   }
   return points;
}

void append(SectionMesh::Points& points, const SectionMesh::Points& next)
{
   points.insert(points.end(), next.begin() + (points.empty() ? 0 : 1), next.end());
}

SectionMesh HoledSquare::section(int eighth) const
{
   constexpr float quarter = 0.5f * std::numbers::pi_v<float>;
   constexpr float diagonal = 0.5f * std::numbers::sqrt2_v<float>;
   const int fine = (eighth < 6) ? 1 : 2;
   const int across = 2 * fine;
   // each screw hole has a square block of its own, whose inner corner lies half way to the opening
   const float block = 0.5f * (diagonal * opening + place - hole);
   const glm::vec2 inner(block, block);
   // the opening may almost touch the sides, so the row between them follows its curve
   SectionMesh::Points rim;
   for (int i = 0; i <= eighth; ++i)
   {
      const float share = static_cast<float>(i) / static_cast<float>(eighth);
      const float reach = glm::mix(0.5f * (opening + half), glm::length(inner), share * share);
      rim.push_back(reach * onCircle(0.5f * quarter * share));
   }
   rim.back() = inner;
   SectionMesh result;
   result.between(arcOf({0.f, 0.f}, opening, 0.f, 0.5f * quarter, eighth), rim);
   result.between(rim, lineOf({half, 0.f}, {half, block}, eighth), across);
   result.mirrorDiagonal();

   const glm::vec2 bend(half - corner, half - corner);
   auto outline = lineOf(inner, {half, block}, across);
   append(outline, lineOf({half, block}, {half, bend.y}, fine));
   append(outline, arcOf(bend, corner, 0.f, quarter, 4 * fine));
   append(outline, lineOf({bend.x, half}, {block, half}, fine));
   append(outline, lineOf({block, half}, inner, across));
   SectionMesh::Points round;
   for (size_t i = 0; i < outline.size(); ++i)
   {
      // half way between evenly spread and straight inwards from the outline
      const float share = static_cast<float>(i) / static_cast<float>(outline.size() - 1);
      const float even = 4.f * quarter * share - 2.f * quarter;
      const auto out = outline[i] - glm::vec2(place, place);
      const bool ends = (i == 0) || (i + 1 == outline.size());
      const float facing = ends ? even : std::atan2(out.y - out.x, out.x + out.y);  // measured from the diagonal
      round.push_back(glm::vec2(place, place) + hole * onCircle(0.5f * (even + facing) + 0.5f * quarter));
   }
   result.between(outline, round, 2);
   result.mirrorX();
   result.mirrorY();
   return result;
}
