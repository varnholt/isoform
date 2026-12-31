#include "core/seamnetwork.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace seamproto
{
namespace
{
constexpr std::size_t none = std::numeric_limits<std::size_t>::max();

/// \brief the triangle edges of a closed surface. Edge 3 * t + i leaves corner i of triangle t.
class HalfEdges
{
public:
   explicit HalfEdges(const PartSurface& surface) : _surface(surface), _opposite(3 * surface.triangles.size(), none)
   {
      std::map<std::pair<uint32_t, uint32_t>, std::size_t> edgeByEnds;
      for (std::size_t e = 0; e < _opposite.size(); ++e)
      {
         const bool isFirst = edgeByEnds.emplace(std::pair{from(e), to(e)}, e).second;
         _isClosed = _isClosed && isFirst && (from(e) != to(e));
      }
      for (std::size_t e = 0; e < _opposite.size(); ++e)
      {
         const auto found = edgeByEnds.find({to(e), from(e)});
         if (found == edgeByEnds.end())
         {
            _isClosed = false;
         }
         else
         {
            _opposite[e] = found->second;
         }
      }
   }

   /// \brief whether every edge joins exactly two triangles that face the same way.
   bool isClosed() const
   {
      return _isClosed;
   }

   std::size_t count() const
   {
      return _opposite.size();
   }

   uint32_t from(std::size_t e) const
   {
      return _surface.triangles[e / 3][e % 3];
   }

   uint32_t to(std::size_t e) const
   {
      return from(next(e));
   }

   std::size_t opposite(std::size_t e) const
   {
      return _opposite[e];
   }

   static std::size_t next(std::size_t e)
   {
      return 3 * (e / 3) + (e + 1) % 3;
   }

private:
   const PartSurface& _surface;
   std::vector<std::size_t> _opposite;
   bool _isClosed = true;
};

bool isSurfaceComplete(const PartSurface& surface)
{
   const auto isKnown = [&](uint32_t v) { return v < surface.positions.size(); };
   return !surface.triangles.empty() && (surface.triangleParts.size() == surface.triangles.size()) &&
          std::ranges::all_of(surface.triangles, [&](const auto& triangle) { return std::ranges::all_of(triangle, isKnown); });
}

/// \brief spreads each region over all triangles it reaches without crossing a part border or a sharp edge.
std::vector<std::size_t> regionByTriangle(const PartSurface& surface, const HalfEdges& edges, float creaseAngle)
{
   std::vector<glm::vec3> normals;
   for (const auto& [a, b, c] : surface.triangles)
   {
      const glm::vec3 across = glm::cross(surface.positions[b] - surface.positions[a], surface.positions[c] - surface.positions[a]);
      const float length = glm::length(across);
      normals.push_back(length > 0.0f ? across / length : glm::vec3{0.0f});
   }
   const auto isDividing = [&](std::size_t e)
   {
      const std::size_t here = e / 3;
      const std::size_t there = edges.opposite(e) / 3;
      const float sine = glm::length(glm::cross(normals[here], normals[there]));
      return (surface.triangleParts[here] != surface.triangleParts[there]) ||
             (std::atan2(sine, glm::dot(normals[here], normals[there])) > creaseAngle);
   };

   std::vector<std::size_t> regions(surface.triangles.size(), none);
   std::size_t regionCount = 0;
   for (std::size_t seed = 0; seed < regions.size(); ++seed)
   {
      if (regions[seed] != none)
      {
         continue;
      }
      regions[seed] = regionCount;
      std::vector<std::size_t> open{seed};
      while (!open.empty())
      {
         const std::size_t t = open.back();
         open.pop_back();
         for (std::size_t e = 3 * t; e < 3 * t + 3; ++e)
         {
            const std::size_t neighbour = edges.opposite(e) / 3;
            if ((regions[neighbour] == none) && !isDividing(e))
            {
               regions[neighbour] = regionCount;
               open.push_back(neighbour);
            }
         }
      }
      ++regionCount;
   }
   return regions;
}

/// \brief joins every region below an area to its neighbour in the same part with the longest shared border, smallest first,
/// and numbers the remaining regions without gaps.
void joinSmallRegions(const PartSurface& surface, const HalfEdges& edges, float smallestArea, std::vector<std::size_t>& regions)
{
   const std::size_t count = *std::ranges::max_element(regions) + 1;
   std::vector<float> areas(count, 0.0f);
   std::vector<int> parts(count, 0);
   for (std::size_t t = 0; t < regions.size(); ++t)
   {
      const auto& [a, b, c] = surface.triangles[t];
      areas[regions[t]] +=
         0.5f * glm::length(glm::cross(surface.positions[b] - surface.positions[a], surface.positions[c] - surface.positions[a]));
      parts[regions[t]] = surface.triangleParts[t];
   }
   std::vector<std::map<std::size_t, float>> borders(count);
   for (std::size_t e = 0; e < edges.count(); ++e)
   {
      const std::size_t here = regions[e / 3];
      const std::size_t there = regions[edges.opposite(e) / 3];
      if ((here != there) && (parts[here] == parts[there]))
      {
         borders[here][there] += glm::distance(surface.positions[edges.from(e)], surface.positions[edges.to(e)]);
      }
   }

   std::vector<std::size_t> joinedTo(count);
   std::iota(joinedTo.begin(), joinedTo.end(), std::size_t{0});
   std::set<std::pair<float, std::size_t>> small;
   for (std::size_t r = 0; r < count; ++r)
   {
      if (areas[r] < smallestArea)
      {
         small.emplace(areas[r], r);
      }
   }
   while (!small.empty())
   {
      const std::size_t region = small.begin()->second;
      small.erase(small.begin());
      if (borders[region].empty())
      {
         continue;
      }
      const std::size_t target = std::ranges::max_element(borders[region], {}, [](const auto& border) { return border.second; })->first;
      small.erase({areas[target], target});
      joinedTo[region] = target;
      areas[target] += areas[region];
      for (const auto& [neighbour, length] : borders[region])
      {
         borders[neighbour].erase(region);
         if (neighbour != target)
         {
            borders[neighbour][target] += length;
            borders[target][neighbour] += length;
         }
      }
      if (areas[target] < smallestArea)
      {
         small.emplace(areas[target], target);
      }
   }

   std::map<std::size_t, std::size_t> renumbered;
   for (auto& region : regions)
   {
      while (joinedTo[region] != region)
      {
         region = joinedTo[region];
      }
      region = renumbered.emplace(region, renumbered.size()).first->second;
   }
}

/// \brief the edges along which two different regions meet, chained up to seams and outlines.
class SeamTracer
{
public:
   SeamTracer(const PartSurface& surface, const HalfEdges& edges, const std::vector<std::size_t>& regions, float cornerReach)
       : _surface(surface), _edges(edges), _regions(regions), _useByEdge(edges.count(), SeamUse{none, false})
   {
      for (std::size_t e = 0; e < _edges.count(); ++e)
      {
         if (isBorder(e))
         {
            _bordersFrom[_edges.from(e)].push_back(e);
         }
      }
      findCorners(cornerReach);
   }

   std::vector<Seam> traceSeams()
   {
      std::vector<Seam> seams;
      // Seams between corners first: what is left afterwards has no corner and is closed.
      for (const bool startsAtCorner : {true, false})
      {
         for (const auto& [vertex, borders] : _bordersFrom)
         {
            if (startsAtCorner && !isCorner(vertex))
            {
               continue;
            }
            for (const std::size_t e : borders)
            {
               if (_useByEdge[e].seam == none)
               {
                  seams.push_back(traceSeam(e, seams.size()));
               }
            }
         }
      }
      return seams;
   }

   /// \brief walks around every region. The seams have to be traced before.
   std::vector<std::pair<std::size_t, std::vector<SeamUse>>> traceOutlines() const
   {
      std::vector<std::pair<std::size_t, std::vector<SeamUse>>> outlines;
      std::vector<bool> visited(_edges.count(), false);
      for (std::size_t first = 0; first < _edges.count(); ++first)
      {
         // Starting where a seam starts keeps the seam in one piece.
         if (!isBorder(first) || visited[first] || !isStartOfUse(first))
         {
            continue;
         }
         std::vector<SeamUse> outline;
         for (std::size_t e = first; !visited[e]; e = nextAroundRegion(e))
         {
            visited[e] = true;
            if (isStartOfUse(e))
            {
               outline.push_back(_useByEdge[e]);
            }
         }
         outlines.emplace_back(_regions[first / 3], std::move(outline));
      }
      return outlines;
   }

private:
   bool isBorder(std::size_t e) const
   {
      return _regions[e / 3] != _regions[_edges.opposite(e) / 3];
   }

   /// \brief whether seams end at a vertex.
   bool isCorner(uint32_t vertex) const
   {
      return _corners.contains(vertex);
   }

   bool isJunction(uint32_t vertex) const
   {
      return _bordersFrom.at(vertex).size() != 2;
   }

   /// \brief the vertices along a border from one of its edges, up to the reach or the next junction, with their distances. There
   /// is always at least one, and the last one may lie beyond the reach.
   std::vector<std::pair<uint32_t, float>> walkAlong(std::size_t e, float reach) const
   {
      const uint32_t start = _edges.from(e);
      std::vector<std::pair<uint32_t, float>> passed;
      float walked = 0.0f;
      while (true)
      {
         const uint32_t reached = _edges.to(e);
         walked += glm::distance(_surface.positions[_edges.from(e)], _surface.positions[reached]);
         passed.emplace_back(reached, walked);
         if ((walked >= reach) || (reached == start) || isJunction(reached))
         {
            return passed;
         }
         const auto& borders = _bordersFrom.at(reached);
         e = borders[0] == _edges.opposite(e) ? borders[1] : borders[0];
      }
   }

   /// \brief the point at a distance along a border, or the next junction when that is closer.
   glm::vec3 placeAlong(std::size_t e, float distance) const
   {
      const auto passed = walkAlong(e, distance);
      const auto& [last, walked] = passed.back();
      const glm::vec3 end = _surface.positions[last];
      if (walked <= distance)
      {
         return end;
      }
      const bool isFirstStep = passed.size() == 1;
      const glm::vec3 start = _surface.positions[isFirstStep ? _edges.from(e) : passed[passed.size() - 2].first];
      const float startDistance = isFirstStep ? 0.0f : passed[passed.size() - 2].second;
      return glm::mix(start, end, (distance - startDistance) / (walked - startDistance));
   }

   /// \brief how far to look for a corner from each vertex that is no junction.
   ///
   /// On a small circle or oval a long reach would see sharp turns. A sixteenth of its length turns a circle by 22 degrees.
   std::map<uint32_t, float> reachByVertex(float wantedReach) const
   {
      constexpr float shareOfLine = 0.0625f;

      std::map<uint32_t, float> reaches;
      for (const auto& [vertex, borders] : _bordersFrom)
      {
         if (isJunction(vertex) || reaches.contains(vertex))
         {
            continue;
         }
         const auto oneWay = walkAlong(borders[0], std::numeric_limits<float>::max());
         const bool isLoop = oneWay.back().first == vertex;
         const auto otherWay =
            isLoop ? std::vector<std::pair<uint32_t, float>>{{vertex, 0.0f}} : walkAlong(borders[1], std::numeric_limits<float>::max());
         const float reach = std::min(wantedReach, shareOfLine * (oneWay.back().second + otherWay.back().second));
         reaches.emplace(vertex, reach);
         for (const auto& way : {oneWay, otherWay})
         {
            for (const auto& [passed, distance] : way)
            {
               reaches.emplace(passed, reach);
            }
         }
      }
      return reaches;
   }

   /// \brief finds where three or more borders meet, and the sharpest points of all sharp turns.
   void findCorners(float wantedReach)
   {
      constexpr float sharpestSmoothTurn = 0.5f;  // the cosine of 60 degrees

      const auto reaches = reachByVertex(wantedReach);
      std::map<uint32_t, float> sharpTurns;  // the cosine of the turn, by vertex
      for (const auto& [vertex, borders] : _bordersFrom)
      {
         if (isJunction(vertex))
         {
            _corners.insert(vertex);
            continue;
         }
         const float reach = reaches.at(vertex);
         const auto directionAlong = [&](std::size_t e)
         {
            const glm::vec3 apart = placeAlong(e, reach) - _surface.positions[vertex];
            const float length = glm::length(apart);
            return length > 0.0f ? apart / length : glm::vec3{0.0f};
         };
         const float turn = -glm::dot(directionAlong(borders[0]), directionAlong(borders[1]));
         if (turn < sharpestSmoothTurn)
         {
            sharpTurns.emplace(vertex, turn);
         }
      }
      for (const auto& [vertex, turn] : sharpTurns)
      {
         const float reach = reaches.at(vertex);
         // One corner bends the line at all vertices within reach, and only the sharpest of them is the corner.
         const auto isSharperNearby = [&](std::size_t e)
         {
            return std::ranges::any_of(
               walkAlong(e, reach),
               [&](const auto& passed)
               {
                  const auto found = sharpTurns.find(passed.first);
                  return isJunction(passed.first) ||
                         ((found != sharpTurns.end()) && (std::pair{found->second, passed.first} < std::pair{turn, vertex}));
               }
            );
         };
         if (std::ranges::none_of(_bordersFrom.at(vertex), isSharperNearby))
         {
            _corners.insert(vertex);
         }
      }
   }

   Seam traceSeam(std::size_t first, std::size_t index)
   {
      Seam seam;
      std::size_t e = first;
      while (true)
      {
         _useByEdge[e] = {index, false};
         _useByEdge[_edges.opposite(e)] = {index, true};
         seam.vertices.push_back(_edges.from(e));
         const uint32_t reached = _edges.to(e);
         if (isCorner(reached))
         {
            seam.vertices.push_back(reached);
            _reversedStarts.insert(_edges.opposite(e));
            break;
         }
         const auto& borders = _bordersFrom.at(reached);
         const std::size_t following = borders[0] == _edges.opposite(e) ? borders[1] : borders[0];
         if (following == first)
         {
            seam.isClosed = true;
            _reversedStarts.insert(_edges.opposite(e));
            break;
         }
         e = following;
      }
      _starts.insert(first);
      return seam;
   }

   bool isStartOfUse(std::size_t e) const
   {
      return _starts.contains(e) || _reversedStarts.contains(e);
   }

   /// \brief the next border edge of the same region, found by turning around the vertex the edge leads to.
   std::size_t nextAroundRegion(std::size_t e) const
   {
      std::size_t following = HalfEdges::next(e);
      while (!isBorder(following))
      {
         following = HalfEdges::next(_edges.opposite(following));
      }
      return following;
   }

   const PartSurface& _surface;
   const HalfEdges& _edges;
   const std::vector<std::size_t>& _regions;
   std::map<uint32_t, std::vector<std::size_t>> _bordersFrom;
   std::set<uint32_t> _corners;
   std::vector<SeamUse> _useByEdge;
   std::set<std::size_t> _starts;          //!< the first edge of each seam
   std::set<std::size_t> _reversedStarts;  //!< the first edge of each seam when it is walked backwards
};

/// \brief vertices minus edges plus triangles.
long long eulerCharacteristic(const PartSurface& surface, const HalfEdges& edges, const Region& region)
{
   std::set<uint32_t> vertices;
   std::set<std::size_t> regionEdges;
   for (const std::size_t t : region.triangles)
   {
      vertices.insert(surface.triangles[t].begin(), surface.triangles[t].end());
      for (std::size_t e = 3 * t; e < 3 * t + 3; ++e)
      {
         regionEdges.insert(std::min(e, edges.opposite(e)));
      }
   }
   return static_cast<long long>(vertices.size()) - static_cast<long long>(regionEdges.size()) +
          static_cast<long long>(region.triangles.size());
}

/// \brief the vertices of a seam with the first one repeated at the end of a closed seam, and the length up to each of them.
struct MeasuredLine
{
   std::vector<glm::vec3> points;
   std::vector<float> lengths;
};

MeasuredLine measureSeam(const PartSurface& surface, const Seam& seam)
{
   MeasuredLine line;
   for (const uint32_t v : seam.vertices)
   {
      line.points.push_back(surface.positions[v]);
   }
   if (seam.isClosed)
   {
      line.points.push_back(line.points.front());
   }
   line.lengths.push_back(0.0f);
   for (std::size_t k = 1; k < line.points.size(); ++k)
   {
      line.lengths.push_back(line.lengths.back() + glm::distance(line.points[k - 1], line.points[k]));
   }
   return line;
}
}  // namespace

std::optional<SeamNetwork> findSeams(const PartSurface& surface, float creaseAngle, float cornerReach, float smallestArea)
{
   if (!isSurfaceComplete(surface))
   {
      return std::nullopt;
   }
   const HalfEdges edges(surface);
   if (!edges.isClosed())
   {
      return std::nullopt;
   }

   auto regions = regionByTriangle(surface, edges, creaseAngle);
   joinSmallRegions(surface, edges, smallestArea, regions);
   SeamNetwork network;
   network.regions.resize(*std::ranges::max_element(regions) + 1);
   for (std::size_t t = 0; t < regions.size(); ++t)
   {
      network.regions[regions[t]].part = surface.triangleParts[t];
      network.regions[regions[t]].triangles.push_back(t);
   }

   SeamTracer tracer(surface, edges, regions, cornerReach);
   network.seams = tracer.traceSeams();
   for (auto& [region, outline] : tracer.traceOutlines())
   {
      network.regions[region].outlines.push_back(std::move(outline));
   }
   for (auto& region : network.regions)
   {
      // Each outline takes one away from the two of a closed ball, each handle takes two.
      region.hasNoHandle = eulerCharacteristic(surface, edges, region) == 2 - static_cast<long long>(region.outlines.size());
   }
   return network;
}

float seamLength(const PartSurface& surface, const Seam& seam)
{
   return measureSeam(surface, seam).lengths.back();
}

int evenSeamCount(const PartSurface& surface, const Seam& seam, float targetEdge)
{
   // A seam that returns to its start may be a whole outline. With a multiple of four edges a round one gets a square lattice.
   const bool isLoop = seam.isClosed || (seam.vertices.front() == seam.vertices.back());
   const int step = isLoop ? 4 : 2;
   const float steps = seamLength(surface, seam) / (static_cast<float>(step) * targetEdge);
   return step * std::max(1, static_cast<int>(std::lround(steps)));
}

std::vector<glm::vec3> pointsAlongSeam(const PartSurface& surface, const Seam& seam, int edgeCount)
{
   const auto line = measureSeam(surface, seam);
   std::vector<glm::vec3> points{line.points.front()};
   std::size_t reached = 1;
   for (int k = 1; k < edgeCount; ++k)
   {
      const float wanted = line.lengths.back() * static_cast<float>(k) / static_cast<float>(edgeCount);
      while ((reached + 1 < line.lengths.size()) && (line.lengths[reached] < wanted))
      {
         ++reached;
      }
      const float step = line.lengths[reached] - line.lengths[reached - 1];
      const float share = step > 0.0f ? std::clamp((wanted - line.lengths[reached - 1]) / step, 0.0f, 1.0f) : 0.0f;
      points.push_back(glm::mix(line.points[reached - 1], line.points[reached], share));
   }
   if (!seam.isClosed)
   {
      points.push_back(line.points.back());
   }
   return points;
}

std::vector<glm::vec3> pointsAlongOutline(
   const std::vector<Seam>& seams,
   const std::vector<SeamUse>& outline,
   const std::vector<std::vector<glm::vec3>>& seamPoints
)
{
   std::vector<glm::vec3> loop;
   for (const auto& use : outline)
   {
      auto points = seamPoints[use.seam];
      if (seams[use.seam].isClosed)
      {
         // Repeating the first point keeps it first in both directions.
         points.push_back(points.front());
      }
      if (use.isReversed)
      {
         std::ranges::reverse(points);
      }
      loop.insert(loop.end(), points.begin(), points.end() - 1);
   }
   return loop;
}
}  // namespace seamproto
