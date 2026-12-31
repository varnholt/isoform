#include "core/seamlayout.h"

#include "core/regionsurface.h"
#include "core/seamcounts.h"
#include "core/seampatch.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <utility>

namespace seamproto
{
namespace
{
constexpr float fullTurn = 2.0f * std::numbers::pi_v<float>;

/// \brief the points of one outline of a region, and the turn at which each of them lies by its length.
struct OutlinePoints
{
   std::vector<glm::vec3> points;
   std::vector<float> turns;
   std::vector<std::size_t> seamStarts;  //!< the first point of each seam around the outline
};

/// \brief a region's surface together with a flat map of it.
class MappedRegion
{
public:
   MappedRegion(const RegionMesh& mesh, const std::vector<glm::vec2>& flat)
       : _mesh(mesh), _surfaceTree(mesh.positions, mesh.triangles), _flatTree(inSpace(flat), mesh.triangles)
   {
   }

   glm::vec3 fromMap(glm::vec3 p) const
   {
      const auto hit = _flatTree.closest(p);
      const auto& [a, b, c] = _mesh.triangles[hit.triangle];
      return hit.weights.x * _mesh.positions[a] + hit.weights.y * _mesh.positions[b] + hit.weights.z * _mesh.positions[c];
   }

   glm::vec3 ontoSurface(glm::vec3 p) const
   {
      return _surfaceTree.closest(p).point;
   }

private:
   static std::vector<glm::vec3> inSpace(const std::vector<glm::vec2>& flat)
   {
      std::vector<glm::vec3> positions;
      for (const auto& p : flat)
      {
         positions.emplace_back(p, 0.0f);
      }
      return positions;
   }

   const RegionMesh& _mesh;
   TriangleTree _surfaceTree;
   TriangleTree _flatTree;
};

OutlinePoints pointsOfOutline(
   const PartSurface& surface,
   const SeamNetwork& network,
   const std::vector<SeamUse>& outline,
   const std::vector<std::vector<glm::vec3>>& seamPoints,
   const std::vector<int>& counts
)
{
   OutlinePoints result{pointsAlongOutline(network.seams, outline, seamPoints), {}, {}};
   float walked = 0.0f;
   for (const auto& use : outline)
   {
      const float length = seamLength(surface, network.seams[use.seam]);
      result.seamStarts.push_back(result.turns.size());
      for (int k = 0; k < counts[use.seam]; ++k)
      {
         result.turns.push_back(walked + length * static_cast<float>(k) / static_cast<float>(counts[use.seam]));
      }
      walked += length;
   }
   for (float& turn : result.turns)
   {
      turn *= fullTurn / walked;
   }
   return result;
}

std::vector<glm::vec3> positionsOf(const RegionMesh& mesh, const std::vector<uint32_t>& vertices)
{
   std::vector<glm::vec3> positions;
   for (const uint32_t v : vertices)
   {
      positions.push_back(mesh.positions[v]);
   }
   return positions;
}

/// \brief a loop seen along the direction its area faces, where it runs counter-clockwise.
std::vector<glm::vec2> seenFromOutside(const std::vector<glm::vec3>& loop)
{
   const glm::vec3 centre = loopCentre(loop);
   glm::vec3 facing{0.0f};
   for (std::size_t k = 0; k < loop.size(); ++k)
   {
      facing += glm::cross(loop[k] - centre, loop[(k + 1) % loop.size()] - centre);
   }
   const auto plane = planeAcross(glm::normalize(facing));
   std::vector<glm::vec2> shape;
   for (const auto& p : loop)
   {
      shape.emplace_back(glm::dot(p, plane[0]), glm::dot(p, plane[1]));
   }
   return shape;
}

/// \brief the rings a region needs besides those of a flat disc: as many as the part of a ball with the same outline length
/// and the same area.
int ringsForArea(float area, const std::vector<glm::vec3>& loop)
{
   const float rimRadius = loopLength(loop) / fullTurn;
   const float heightSquared = area / std::numbers::pi_v<float> - rimRadius * rimRadius;
   if (heightSquared <= 0.0f)
   {
      return 0;
   }
   const float radius = area / (fullTurn * std::sqrt(heightSquared));
   return ringsForBulge(radius, loop, area / (2.0f * fullTurn * radius * radius));
}

/// \brief spreads a patch out on the flat map, takes it back to the surface, and evens it out there. The patch begins with
/// the vertices of the outline.
void arrangeOnRegion(Patch& patch, const MappedRegion& region, const OutlinePoints& outline)
{
   const Surface stay = [](glm::vec3 p) { return p; };
   spreadOut(patch, {stay, stay});
   for (std::size_t v = 0; v < patch.positions.size(); ++v)
   {
      patch.positions[v] = v < outline.points.size() ? outline.points[v] : region.fromMap(patch.positions[v]);
   }
   const Surface ontoRegion = [&](glm::vec3 p) { return region.ontoSurface(p); };
   squareUp(patch, ontoRegion);
   mendWorstCorners(patch, ontoRegion);
}

/// \brief the value at a turn of a closed loop of flat points, between the two loop vertices around it.
glm::vec2 flatPointAtTurn(const std::vector<glm::vec2>& loop, const std::vector<float>& turns, float turn)
{
   const auto after = static_cast<std::size_t>(std::ranges::upper_bound(turns, turn) - turns.begin());
   const std::size_t before = after - 1;
   const float end = after < turns.size() ? turns[after] : fullTurn;
   const float step = end - turns[before];
   return glm::mix(loop[before], loop[after % loop.size()], step > 0.0f ? std::clamp((turn - turns[before]) / step, 0.0f, 1.0f) : 0.0f);
}

std::vector<glm::vec2> onCircle(const std::vector<float>& turns)
{
   std::vector<glm::vec2> places;
   for (const float turn : turns)
   {
      places.emplace_back(std::cos(turn), std::sin(turn));
   }
   return places;
}

/// \brief the path of a right-angled outline on the lattice, or nothing when it does not close.
std::vector<glm::ivec2> pathOfOutline(const OutlinePoints& outline, const std::vector<int>& cornerTurns)
{
   if (cornerTurns.empty())
   {
      return {};
   }
   std::vector<int> turnAtPoint(outline.points.size(), 0);
   for (std::size_t corner = 0; corner < cornerTurns.size(); ++corner)
   {
      turnAtPoint[outline.seamStarts[corner]] = cornerTurns[corner];
   }
   return pathWithTurns(turnAtPoint);
}

/// \brief covers a region with one outline. The turns at its corners are empty when it has no right angles.
Patch fillDisc(const RegionMesh& mesh, const OutlinePoints& outline, const std::vector<int>& cornerTurns)
{
   const auto vertexTurns = turnsAlongLoop(positionsOf(mesh, mesh.outlines.front()));
   const auto startOnMap = [&](const std::vector<glm::vec2>& places)
   {
      Patch patch;
      for (const auto& place : places)
      {
         patch.add(glm::vec3(place, 0.0f), true);
      }
      return patch;
   };
   std::vector<uint32_t> loop(outline.points.size());
   std::iota(loop.begin(), loop.end(), uint32_t{0});

   // Rings around a lattice suit a round outline, a lattice alone suits one with four corners.
   const auto circle = onCircle(outline.turns);
   const Window window = fitWindow(seenFromOutside(outline.points));
   const MappedRegion disc(mesh, flatten(mesh, onCircle(vertexTurns)));
   std::vector<Patch> candidates(2, startOnMap(circle));
   fillLoop(candidates[0], loop, window, ringsForArea(areaOf(mesh), outline.points));
   arrangeOnRegion(candidates[0], disc, outline);
   fillLoopWithLattice(candidates[1], loop, pathAroundWindow(window));
   arrangeOnRegion(candidates[1], disc, outline);

   // A region with right angles is laid flat in the shape of its own lattice, which a circle would squeeze.
   if (const auto path = pathOfOutline(outline, cornerTurns); !path.empty())
   {
      const std::vector<glm::vec2> places(path.begin(), path.end());
      std::vector<glm::vec2> vertexPlaces;
      for (const float turn : vertexTurns)
      {
         vertexPlaces.push_back(flatPointAtTurn(places, outline.turns, turn));
      }
      const MappedRegion lattice(mesh, flatten(mesh, vertexPlaces));
      auto& candidate = candidates.emplace_back(startOnMap(places));
      fillLoopWithLattice(candidate, loop, path);
      arrangeOnRegion(candidate, lattice, outline);
   }
   return *std::ranges::max_element(candidates, {}, [](const Patch& patch) { return worstCornerShape(patch); });
}

/// \brief a point on the flat map of a tube: the turn around the closed end and the logarithm of the distance from it.
///
/// A tube becomes a straight band in these coordinates, so that evenly spaced rings stay evenly spaced.
struct BandPoint
{
   float turn = 0.0f;
   float height = 0.0f;
};

float shortestTurn(float turn)
{
   return std::remainder(turn, fullTurn);
}

/// \brief turns an end of a tube until its points face the points of the other end best, and unwinds the turns.
std::vector<BandPoint> facingPoints(const std::vector<BandPoint>& from, const std::vector<BandPoint>& to, std::size_t& bestShift)
{
   std::vector<BandPoint> best;
   float smallestTwist = std::numeric_limits<float>::max();
   for (std::size_t shift = 0; shift < to.size(); ++shift)
   {
      std::vector<BandPoint> facing;
      float twist = 0.0f;
      for (std::size_t k = 0; k < to.size(); ++k)
      {
         BandPoint point = to[(k + shift) % to.size()];
         const float previous = k == 0 ? from.front().turn : facing.back().turn;
         point.turn = previous + shortestTurn(point.turn - previous);
         twist += (point.turn - from[k].turn) * (point.turn - from[k].turn);
         facing.push_back(point);
      }
      if (twist < smallestTwist)
      {
         smallestTwist = twist;
         best = std::move(facing);
         bestShift = shift;
      }
   }
   return best;
}

/// \brief covers a tube with rings that all have the count of its two ends.
Patch fillTube(const RegionMesh& mesh, const std::array<OutlinePoints, 2>& ends, float targetEdge)
{
   constexpr int measuringSteps = 16;

   // A fan closes the second end, so that the tube can be flattened like a disc.
   RegionMesh closed = mesh;
   const auto hub = static_cast<uint32_t>(mesh.positions.size());
   const auto& hole = mesh.outlines[1];
   closed.positions.push_back(loopCentre(positionsOf(mesh, hole)));
   for (std::size_t k = 0; k < hole.size(); ++k)
   {
      closed.triangles.push_back({hole[(k + 1) % hole.size()], hole[k], hub});
   }
   auto flat = flatten(closed, onCircle(turnsAlongLoop(positionsOf(mesh, mesh.outlines[0]))));
   const glm::vec2 middle = flat[hub];
   flat.pop_back();
   for (auto& p : flat)
   {
      p -= middle;
   }
   const MappedRegion region(mesh, flat);

   std::array<std::vector<BandPoint>, 2> band;
   for (std::size_t end = 0; end < 2; ++end)
   {
      const auto turns = turnsAlongLoop(positionsOf(mesh, mesh.outlines[end]));
      std::vector<glm::vec2> loop;
      for (const uint32_t v : mesh.outlines[end])
      {
         loop.push_back(flat[v]);
      }
      for (const float turn : ends[end].turns)
      {
         const glm::vec2 p = flatPointAtTurn(loop, turns, turn);
         band[end].push_back({std::atan2(p.y, p.x), std::log(glm::length(p))});
      }
   }
   for (std::size_t k = 1; k < band[0].size(); ++k)
   {
      band[0][k].turn = band[0][k - 1].turn + shortestTurn(band[0][k].turn - band[0][k - 1].turn);
   }
   // Both outlines have the tube on their left, so they run in opposite directions around it.
   auto farPoints = ends[1].points;
   std::ranges::reverse(farPoints);
   std::ranges::reverse(band[1]);
   std::size_t shift = 0;
   const auto far = facingPoints(band[0], band[1], shift);
   std::ranges::rotate(farPoints, farPoints.begin() + static_cast<std::ptrdiff_t>(shift));

   const auto pointBetween = [&](std::size_t k, float share)
   {
      const float turn = glm::mix(band[0][k].turn, far[k].turn, share);
      const float distance = std::exp(glm::mix(band[0][k].height, far[k].height, share));
      return region.fromMap({distance * std::cos(turn), distance * std::sin(turn), 0.0f});
   };
   const std::size_t count = farPoints.size();
   float averageLength = 0.0f;
   for (std::size_t k = 0; k < count; ++k)
   {
      for (int step = 0; step < measuringSteps; ++step)
      {
         const float share = static_cast<float>(step) / static_cast<float>(measuringSteps);
         const float nextShare = static_cast<float>(step + 1) / static_cast<float>(measuringSteps);
         averageLength += glm::distance(pointBetween(k, share), pointBetween(k, nextShare)) / static_cast<float>(count);
      }
   }

   Patch patch;
   const int rows = segmentsFor(averageLength, targetEdge);
   auto outer = addLoop(patch, ends[0].points);
   for (int row = 1; row < rows; ++row)
   {
      std::vector<uint32_t> inner;
      for (std::size_t k = 0; k < count; ++k)
      {
         inner.push_back(patch.add(pointBetween(k, static_cast<float>(row) / static_cast<float>(rows)), false));
      }
      addBand(patch, outer, inner);
      outer = std::move(inner);
   }
   addBand(patch, outer, addLoop(patch, farPoints));
   const Surface ontoRegion = [&](glm::vec3 p) { return region.ontoSurface(p); };
   squareUp(patch, ontoRegion);
   mendWorstCorners(patch, ontoRegion);
   return patch;
}
}  // namespace

std::expected<Layout, std::string> layOutParts(const PartSurface& surface, float creaseAngle, float targetEdge)
{
   constexpr float weldShare = 1.0e-3f;  // of the edge length, so that the size of the model does not matter

   const auto network = findSeams(surface, creaseAngle);
   if (!network)
   {
      return std::unexpected("the surface is not closed");
   }
   for (const auto& region : network->regions)
   {
      if (!region.isDisc() && !isTube(*network, region))
      {
         return std::unexpected(
            "part " + std::to_string(region.part) + " has a region with " + std::to_string(region.outlines.size()) +
            " outlines that is neither a disc nor a tube between two closed seams"
         );
      }
   }

   std::vector<RegionMesh> meshes;
   std::vector<std::vector<int>> turnsByRegion;
   for (const auto& region : network->regions)
   {
      meshes.push_back(meshOfRegion(surface, *network, region));
      turnsByRegion.push_back(cornerTurns(*network, region, meshes.back()));
   }

   Layout layout;
   layout.seamCounts = chooseSeamCounts(surface, *network, turnsByRegion, targetEdge);
   std::vector<std::vector<glm::vec3>> seamPoints;
   for (std::size_t s = 0; s < network->seams.size(); ++s)
   {
      seamPoints.push_back(pointsAlongSeam(surface, network->seams[s], layout.seamCounts[s]));
   }

   Builder build(layout, weldShare * targetEdge);
   for (std::size_t r = 0; r < network->regions.size(); ++r)
   {
      const auto& region = network->regions[r];
      const auto outlinePoints = [&](std::size_t outline)
      { return pointsOfOutline(surface, *network, region.outlines[outline], seamPoints, layout.seamCounts); };
      const auto patch = region.isDisc() ? fillDisc(meshes[r], outlinePoints(0), turnsByRegion[r])
                                         : fillTube(meshes[r], {outlinePoints(0), outlinePoints(1)}, targetEdge);
      append(build, region.part, patch);
   }
   orientConsistently(layout.mesh);
   return layout;
}
}  // namespace seamproto
