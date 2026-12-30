#include "core/seamproto.h"

#include "core/seampatch.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace seamproto
{
namespace
{

/// \brief a flat disc across the z axis inside a closed rim.
Patch flatDisc(const std::vector<glm::vec3>& rim)
{
   std::vector<glm::vec2> shape;
   for (const auto& p : rim)
   {
      shape.emplace_back(p.x, p.y);
   }
   const Surface plane = [height = rim.front().z](glm::vec3 p) { return glm::vec3{p.x, p.y, height}; };

   Patch patch;
   fillLoop(patch, addLoop(patch, rim), fitWindow(shape), 0);
   spreadOut(patch, {plane, plane});
   squareUp(patch, plane);
   return patch;
}

/// \brief a sphere laid out like a box: a lattice on each of six faces. The top face can be widened, so that it has room
/// for a large hole; the faces below then shrink without shearing.
class BoxSphere
{
public:
   /// \brief the frame holds the directions of the top face's lattice and the direction of its middle.
   BoxSphere(const Sphere& sphere, const glm::mat3& frame, float topHalfAngle, float targetEdge, glm::ivec2 windowSize)
       : _sphere(sphere), _frame(frame), _widening(std::tan(0.5f * topHalfAngle) / std::tan(0.5f * quarterFace))
   {
      const float bottomHalfAngle = 2.0f * std::atan(std::tan(0.5f * quarterFace) / _widening);
      const int wantedCells = segmentsFor(2.0f * quarterFace * sphere.radius, targetEdge);
      _cells = {
         cellsAroundWindow(wantedCells, windowSize.x),
         cellsAroundWindow(wantedCells, windowSize.y),
         segmentsFor((std::numbers::pi_v<float> - topHalfAngle - bottomHalfAngle) * sphere.radius, targetEdge)
      };
   }

   glm::ivec2 topCells() const
   {
      return {_cells.x, _cells.y};
   }

   glm::vec3 topPoint(int i, int j) const
   {
      return point({i, j, _cells.z});
   }

   /// \brief adds the four side faces and the bottom face.
   void appendBelowTop(Builder& build, int part) const
   {
      for (int x = 0; x < _cells.x; ++x)
      {
         for (int z = 0; z < _cells.z; ++z)
         {
            appendQuad(build, part, {x, 0, z}, {1, 0, 0}, {0, 0, 1});
            appendQuad(build, part, {x, _cells.y, z}, {1, 0, 0}, {0, 0, 1});
         }
         for (int y = 0; y < _cells.y; ++y)
         {
            appendQuad(build, part, {x, y, 0}, {1, 0, 0}, {0, 1, 0});
         }
      }
      for (int y = 0; y < _cells.y; ++y)
      {
         for (int z = 0; z < _cells.z; ++z)
         {
            appendQuad(build, part, {0, y, z}, {0, 1, 0}, {0, 0, 1});
            appendQuad(build, part, {_cells.x, y, z}, {0, 1, 0}, {0, 0, 1});
         }
      }
   }

   static constexpr float quarterFace = 0.25f * std::numbers::pi_v<float>;  //!< from a face's middle to its edge

private:
   glm::vec3 point(glm::ivec3 corner) const
   {
      const auto onAxis = [&](int axis)
      { return std::tan((2.0f * static_cast<float>(corner[axis]) / static_cast<float>(_cells[axis]) - 1.0f) * quarterFace); };
      const glm::vec3 p = glm::normalize(glm::vec3{onAxis(0), onAxis(1), onAxis(2)});

      // Scaling the stereographic projection from the bottom widens the top and keeps every angle.
      const float below = _widening * _widening * (1.0f - p.z);
      const float above = 1.0f + p.z;
      const float sideways = 2.0f * _widening / (above + below);
      const glm::vec3 widened{sideways * p.x, sideways * p.y, (above - below) / (above + below)};
      return _sphere.centre + _sphere.radius * (_frame * widened);
   }

   void appendQuad(Builder& build, int part, glm::ivec3 corner, glm::ivec3 a, glm::ivec3 b) const
   {
      build.quad(
         part,
         build.vertex(point(corner)),
         build.vertex(point(corner + a)),
         build.vertex(point(corner + a + b)),
         build.vertex(point(corner + b))
      );
   }

   Sphere _sphere;
   glm::mat3 _frame;
   float _widening;
   glm::ivec3 _cells{0};
};

/// \brief a loop on a sphere, seen from the middle of the sphere.
struct SphereLoop
{
   std::vector<glm::vec3> points;    //!< counter-clockwise seen from outside
   std::vector<glm::vec3> sideways;  //!< the direction from the loop's middle to each point
   std::vector<float> angles;        //!< how far each point is from the loop's middle
   float widestAngle = 0.0f;
};

/// \brief the angle from one direction to another, counter-clockwise when seen against the axis.
float turnAround(glm::vec3 axis, glm::vec3 from, glm::vec3 to)
{
   return std::atan2(glm::dot(axis, glm::cross(from, to)), glm::dot(from, to));
}

/// \brief measures a loop from a direction it runs around, and turns it counter-clockwise.
SphereLoop measureLoop(const Sphere& sphere, std::vector<glm::vec3> points, glm::vec3 middle)
{
   const auto sidewaysOf = [&](glm::vec3 p)
   {
      const glm::vec3 direction = p - sphere.centre;
      return glm::normalize(direction - glm::dot(direction, middle) * middle);
   };
   // Counting the turns around the middle also works for a few coarse points, whose area may face the wrong way.
   float turned = 0.0f;
   for (std::size_t k = 0; k < points.size(); ++k)
   {
      turned += turnAround(middle, sidewaysOf(points[k]), sidewaysOf(points[(k + 1) % points.size()]));
   }
   if (turned < 0.0f)
   {
      std::reverse(points.begin(), points.end());
   }

   SphereLoop loop;
   loop.points = std::move(points);
   for (const auto& p : loop.points)
   {
      loop.sideways.push_back(sidewaysOf(p));
      loop.angles.push_back(std::acos(std::clamp(glm::dot(p - sphere.centre, middle) / sphere.radius, -1.0f, 1.0f)));
      loop.widestAngle = std::max(loop.widestAngle, loop.angles.back());
   }
   return loop;
}

/// \brief the middle of what a hole leaves of a sphere.
glm::vec3 middleOfRest(const Sphere& sphere, const SphereLoop& hole, float holeShare)
{
   constexpr float mostlyCovered = 0.75f;
   if (holeShare > mostlyCovered)
   {
      return glm::normalize(loopCentre(hole.points) - sphere.centre);
   }
   glm::vec3 holeFacing{0.0f};
   for (std::size_t k = 0; k < hole.points.size(); ++k)
   {
      holeFacing += glm::cross(hole.points[k] - sphere.centre, hole.points[(k + 1) % hole.points.size()] - sphere.centre);
   }
   return -glm::normalize(holeFacing);
}

/// \brief the share of the sphere inside a loop, seen from the loop's middle.
float enclosedShare(const SphereLoop& loop, glm::vec3 middle)
{
   float solidAngle = 0.0f;
   for (std::size_t k = 0; k < loop.points.size(); ++k)
   {
      const std::size_t next = (k + 1) % loop.points.size();
      const float averageHeight = 0.5f * (std::cos(loop.angles[k]) + std::cos(loop.angles[next]));
      solidAngle += turnAround(middle, loop.sideways[k], loop.sideways[next]) * (1.0f - averageHeight);
   }
   return solidAngle / (4.0f * std::numbers::pi_v<float>);
}

/// \brief the window that fits a loop, in the plane across the loop's middle.
Window fitWindow(const SphereLoop& loop, const std::array<glm::vec3, 2>& plane)
{
   std::vector<glm::vec2> shape;
   for (std::size_t k = 0; k < loop.points.size(); ++k)
   {
      shape.push_back(loop.angles[k] * glm::vec2{glm::dot(loop.sideways[k], plane[0]), glm::dot(loop.sideways[k], plane[1])});
   }
   return seamproto::fitWindow(shape);
}

/// \brief maps a sphere to a plane and keeps every angle. The point opposite to the middle has no place on the map.
///
/// Circles stay circles, so a region left by round holes is convex on the map when that point lies in all of the holes.
FlatMap mapAround(const Sphere& sphere, glm::vec3 middle)
{
   const auto toMap = [=](glm::vec3 p)
   {
      const glm::vec3 direction = glm::normalize(p - sphere.centre);
      const float height = glm::dot(direction, middle);
      return (direction - height * middle) / std::max(1.0f + height, std::numeric_limits<float>::epsilon());
   };
   const auto fromMap = [=](glm::vec3 p)
   {
      const float squared = glm::dot(p, p);
      return sphere.centre + sphere.radius * (2.0f * p + (1.0f - squared) * middle) / (1.0f + squared);
   };
   return {toMap, fromMap};
}

/// \brief arranges a patch on a sphere from several views and keeps the one with the best worst corner.
///
/// The view against the safe direction cannot fold, but it may look at the region from far aside and crowd its quads. The
/// view onto the region's own middle spaces them evenly, but its outline may not be convex.
void arrangeOnSphere(Patch& patch, const Sphere& sphere, glm::vec3 regionMiddle, glm::vec3 safeMiddle)
{
   const Surface ontoSphere = [&](glm::vec3 p) { return sphere.centre + sphere.radius * glm::normalize(p - sphere.centre); };

   Patch best;
   float bestShape = -std::numeric_limits<float>::max();
   for (const float safeShare : {0.0f, 0.5f, 1.0f})
   {
      const glm::vec3 middle = glm::mix(regionMiddle, safeMiddle, safeShare);
      if (glm::dot(middle, middle) <= 0.0f)
      {
         continue;
      }
      Patch arranged = patch;
      spreadOut(arranged, mapAround(sphere, glm::normalize(middle)));
      squareUp(arranged, ontoSphere);
      const float shape = worstCornerShape(arranged);
      if (shape > bestShape)
      {
         bestShape = shape;
         best = std::move(arranged);
      }
   }
   patch = std::move(best);
}

/// \brief covers what a hole leaves of a sphere. The loop around the hole needs an even number of points, at least four.
void appendHoledSphere(
   Builder& build,
   int part,
   const Sphere& sphere,
   const std::vector<glm::vec3>& loop,
   glm::vec3 holeMiddle,
   float targetEdge
)
{
   constexpr float widestRingStretch = 2.0f;  // rings keep the hole's count and may get this much wider at the equator

   const Surface ontoSphere = [&](glm::vec3 p) { return sphere.centre + sphere.radius * glm::normalize(p - sphere.centre); };
   const auto hole = measureLoop(sphere, loop, holeMiddle);
   const auto plane = planeAcross(holeMiddle);
   const float holeShare = enclosedShare(hole, holeMiddle);
   const float equator = 2.0f * std::numbers::pi_v<float> * sphere.radius;

   Patch patch;
   if ((holeShare < 0.5f) && (loopLength(hole.points) * widestRingStretch < equator))
   {
      const auto window = fitWindow(hole, plane);
      const float roomForOneRow = hole.widestAngle + targetEdge / sphere.radius;
      const float halfOfTheRest = 0.5f * (hole.widestAngle + std::numbers::pi_v<float>);
      const float topHalfAngle = std::max(BoxSphere::quarterFace, std::min(roomForOneRow, halfOfTheRest));
      const glm::vec3 xAxis = window.xAxis.x * plane[0] + window.xAxis.y * plane[1];
      const BoxSphere box(sphere, glm::mat3(xAxis, glm::cross(holeMiddle, xAxis), holeMiddle), topHalfAngle, targetEdge, window.size);
      box.appendBelowTop(build, part);

      auto points = hole.points;
      std::rotate(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(window.start), points.end());
      patch = latticeAroundHole(box.topCells(), window.size, points, [&](int i, int j) { return box.topPoint(i, j); });
      spreadOut(patch, mapAround(sphere, holeMiddle));
      squareUp(patch, ontoSphere);
   }
   else
   {
      const glm::vec3 restMiddle = middleOfRest(sphere, hole, holeShare);
      const auto rest = measureLoop(sphere, hole.points, restMiddle);
      const auto core = fitWindow(rest, planeAcross(restMiddle));
      fillLoop(patch, addLoop(patch, rest.points), core, ringsForBulge(sphere.radius, rest.points, 1.0f - holeShare));
      arrangeOnSphere(patch, sphere, restMiddle, -holeMiddle);
   }
   append(build, part, patch);
}

bool contains(const Sphere& sphere, glm::vec3 p)
{
   return glm::distance(p, sphere.centre) < sphere.radius;
}

/// \brief the arc on which two spheres meet, from one junction to the other, on the side outside the third sphere.
class SeamArc
{
public:
   SeamArc(const Sphere& a, const Sphere& b, const Sphere& third, glm::vec3 from, glm::vec3 to) : _from(from), _to(to)
   {
      const glm::vec3 apart = b.centre - a.centre;
      const float distance = glm::length(apart);
      _axis = apart / distance;
      const float along = 0.5f * (distance + (a.radius * a.radius - b.radius * b.radius) / distance);
      _centre = a.centre + along * _axis;

      const glm::vec3 start = _from - _centre;
      const glm::vec3 end = _to - _centre;
      _angle = std::atan2(glm::dot(_axis, glm::cross(start, end)), glm::dot(start, end));
      if (contains(third, point(0.5f)))
      {
         _angle -= std::copysign(2.0f * std::numbers::pi_v<float>, _angle);
      }
   }

   float length() const
   {
      return std::abs(_angle) * glm::distance(_from, _centre);
   }

   /// \brief count + 1 points; the first and the last are the junctions themselves, so that all seams share them.
   std::vector<glm::vec3> points(int count) const
   {
      std::vector<glm::vec3> result{_from};
      for (int k = 1; k < count; ++k)
      {
         result.push_back(point(static_cast<float>(k) / static_cast<float>(count)));
      }
      result.push_back(_to);
      return result;
   }

private:
   glm::vec3 point(float share) const
   {
      const glm::vec3 start = _from - _centre;
      const float angle = share * _angle;
      return _centre + std::cos(angle) * start + std::sin(angle) * glm::cross(_axis, start);
   }

   glm::vec3 _from;
   glm::vec3 _to;
   glm::vec3 _axis{0.0f};
   glm::vec3 _centre{0.0f};
   float _angle = 0.0f;
};

/// \brief picks one edge count per seam so that every part gets an even number of edges around it.
///
/// Only a region with an even outline can be all quads. Each part touches two of the three seams, so the three counts have
/// to be all even or all odd: the choice that stays closer to the wanted edge length wins.
std::array<int, 3> countsForJunction(const std::vector<SeamArc>& arcs, float targetEdge)
{
   constexpr int fewestEdges = 2;

   std::array<int, 3> best{};
   float smallestError = std::numeric_limits<float>::max();
   for (const int parity : {0, 1})
   {
      std::array<int, 3> counts{};
      float error = 0.0f;
      for (std::size_t s = 0; s < counts.size(); ++s)
      {
         const float wanted = arcs[s].length() / targetEdge;
         counts[s] =
            std::max(fewestEdges + parity, 2 * static_cast<int>(std::lround(0.5f * (wanted - static_cast<float>(parity)))) + parity);
         error += std::abs(std::log(static_cast<float>(counts[s]) / wanted));
      }
      if (error < smallestError)
      {
         smallestError = error;
         best = counts;
      }
   }
   return best;
}

/// \brief the two points that lie on all three spheres, or nothing.
std::optional<std::array<glm::vec3, 2>> commonPoints(const std::array<Sphere, 3>& spheres)
{
   const auto& [a, b, c] = spheres;
   const glm::vec3 toB = b.centre - a.centre;
   const glm::vec3 toC = c.centre - a.centre;
   const glm::vec3 across = glm::cross(toB, toC);
   const float acrossSquared = glm::dot(across, across);
   if (acrossSquared <= 0.0f)
   {
      return std::nullopt;
   }

   // Both points have the same distance to the plane through the three centres; this is their common foot on it.
   const float powerB = 0.5f * (glm::dot(toB, toB) + a.radius * a.radius - b.radius * b.radius);
   const float powerC = 0.5f * (glm::dot(toC, toC) + a.radius * a.radius - c.radius * c.radius);
   const glm::vec3 foot = (powerB * glm::cross(toC, across) + powerC * glm::cross(across, toB)) / acrossSquared;
   const float heightSquared = a.radius * a.radius - glm::dot(foot, foot);
   if (heightSquared <= 0.0f)
   {
      return std::nullopt;
   }
   const glm::vec3 up = across * std::sqrt(heightSquared / acrossSquared);
   return std::array<glm::vec3, 2>{a.centre + foot + up, a.centre + foot - up};
}

/// \brief the direction in which two others cover a sphere most deeply, or nothing when they do not overlap on it.
std::optional<glm::vec3> coveredDirection(const Sphere& sphere, const Sphere& other, const Sphere& another)
{
   constexpr int steps = 256;

   struct Cap
   {
      glm::vec3 direction;
      float cosine;  //!< of the angle from the cap's middle to its edge
   };
   const auto capOf = [&](const Sphere& cover)
   {
      const glm::vec3 apart = cover.centre - sphere.centre;
      const float distance = glm::length(apart);
      const float along = 0.5f * (distance + (sphere.radius * sphere.radius - cover.radius * cover.radius) / distance);
      return Cap{apart / distance, along / sphere.radius};
   };
   const Cap first = capOf(other);
   const Cap second = capOf(another);

   std::optional<glm::vec3> best;
   float bestClearance = 0.0f;
   for (int step = 0; step <= steps; ++step)
   {
      const glm::vec3 between = glm::mix(first.direction, second.direction, static_cast<float>(step) / static_cast<float>(steps));
      if (glm::dot(between, between) <= 0.0f)
      {
         continue;
      }
      const glm::vec3 direction = glm::normalize(between);
      const float clearance =
         std::min(glm::dot(direction, first.direction) - first.cosine, glm::dot(direction, second.direction) - second.cosine);
      if (clearance > bestClearance)
      {
         bestClearance = clearance;
         best = direction;
      }
   }
   return best;
}
/// \brief one face of a plate with a round hole, and the points around its outline.
struct HoledSquare
{
   Patch patch;
   std::vector<glm::vec3> outline;
};

/// \brief rings from the hole to the outline, which gets the hole's count. The hole needs a point on each diagonal.
HoledSquare ringsInSquare(float halfSide, const std::vector<glm::vec3>& hole, float targetEdge)
{
   HoledSquare result;
   float averageLength = 0.0f;
   for (const auto& p : hole)
   {
      // Straight out from the middle, so that the lines between the rings do not lean.
      const float reach = halfSide / std::max(std::abs(p.x), std::abs(p.y));
      result.outline.emplace_back(reach * p.x, reach * p.y, p.z);
      averageLength += glm::distance(p, result.outline.back()) / static_cast<float>(hole.size());
   }

   const int rows = segmentsFor(averageLength, targetEdge);
   auto outer = addLoop(result.patch, result.outline);
   for (int row = 1; row <= rows; ++row)
   {
      std::vector<glm::vec3> points;
      for (std::size_t k = 0; k < hole.size(); ++k)
      {
         points.push_back(glm::mix(result.outline[k], hole[k], static_cast<float>(row) / static_cast<float>(rows)));
      }
      const auto inner = addLoop(result.patch, points);
      addBand(result.patch, outer, inner);
      outer = inner;
   }
   return result;
}

/// \brief a lattice of quads of the wanted size, with a window for the hole.
HoledSquare latticeInSquare(float halfSide, const std::vector<glm::vec3>& hole, float targetEdge)
{
   HoledSquare result;
   const float z = hole.front().z;
   const int windowSide = static_cast<int>(hole.size()) / 4;
   const int cells = cellsAroundWindow(segmentsFor(2.0f * halfSide, targetEdge), windowSide);
   const auto onSide = [&](int index) { return halfSide * (2.0f * static_cast<float>(index) / static_cast<float>(cells) - 1.0f); };
   const auto latticePoint = [&](int i, int j) { return glm::vec3{onSide(i), onSide(j), z}; };
   for (const auto& corner : windowLoop({0, 0}, {cells, cells}))
   {
      result.outline.push_back(latticePoint(corner.x, corner.y));
   }
   result.patch = latticeAroundHole({cells, cells}, {windowSide, windowSide}, hole, latticePoint);
   const Surface plane = [z](glm::vec3 p) { return glm::vec3{p.x, p.y, z}; };
   spreadOut(result.patch, {plane, plane});
   squareUp(result.patch, plane);
   return result;
}
}  // namespace

Layout plateWithCylinder(float halfSide, float thickness, float radius, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // The one count shared by both circles: a multiple of four, so that a point of the circle lies on each diagonal.
   const int circleCount = 4 * segmentsFor(0.5f * std::numbers::pi_v<float> * radius, targetEdge);
   const int height = segmentsFor(thickness, targetEdge);
   const float halfThickness = 0.5f * thickness;
   const auto circle = [&](float z)
   {
      constexpr float lowestCorner = -0.75f * std::numbers::pi_v<float>;
      std::vector<glm::vec3> points;
      for (int k = 0; k < circleCount; ++k)
      {
         const float angle = lowestCorner + 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(circleCount);
         points.emplace_back(radius * std::cos(angle), radius * std::sin(angle), z);
      }
      return points;
   };

   // The lattice keeps its density around a small hole. Rings are better when the hole leaves only a thin frame.
   const auto lattice = latticeInSquare(halfSide, circle(halfThickness), targetEdge);
   const auto rings = ringsInSquare(halfSide, circle(halfThickness), targetEdge);
   const auto& best = worstCornerShape(rings.patch) > worstCornerShape(lattice.patch) ? rings : lattice;
   for (const float z : {halfThickness, -halfThickness})
   {
      auto patch = best.patch;
      for (auto& p : patch.positions)
      {
         p.z = z;
      }
      append(build, 0, patch);
   }

   const auto appendWall = [&](int part, const std::vector<glm::vec3>& top)
   {
      const auto wallVertex = [&](std::size_t k, int row)
      {
         const glm::vec3 p = top[k % top.size()];
         return build.vertex({p.x, p.y, halfThickness - thickness * static_cast<float>(row) / static_cast<float>(height)});
      };
      for (std::size_t k = 0; k < top.size(); ++k)
      {
         for (int row = 0; row < height; ++row)
         {
            build.quad(part, wallVertex(k, row), wallVertex(k + 1, row), wallVertex(k + 1, row + 1), wallVertex(k, row + 1));
         }
      }
   };
   appendWall(0, best.outline);
   appendWall(1, circle(halfThickness));

   orientConsistently(layout.mesh);
   layout.seamCounts = {circleCount, circleCount};
   return layout;
}

Layout unionOfBoxes(glm::vec3 minA, glm::vec3 maxA, glm::vec3 minB, glm::vec3 maxB, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // Per axis: the box edges cut the lattice; every interval between two cuts gets the same number of cells.
   std::array<std::vector<float>, 3> lattice;
   for (int axis = 0; axis < 3; ++axis)
   {
      std::vector<float> cuts{minA[axis], maxA[axis], minB[axis], maxB[axis]};
      std::sort(cuts.begin(), cuts.end());
      cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
      lattice[axis].push_back(cuts.front());
      for (std::size_t c = 0; c + 1 < cuts.size(); ++c)
      {
         const int cells = segmentsFor(cuts[c + 1] - cuts[c], targetEdge);
         for (int s = 1; s <= cells; ++s)
         {
            lattice[axis].push_back(cuts[c] + (cuts[c + 1] - cuts[c]) * s / cells);
         }
      }
   }

   const glm::ivec3 cells{
      static_cast<int>(lattice[0].size()) - 1, static_cast<int>(lattice[1].size()) - 1, static_cast<int>(lattice[2].size()) - 1
   };
   auto inside = [&](glm::vec3 p, glm::vec3 lo, glm::vec3 hi)
   { return p.x > lo.x && p.x < hi.x && p.y > lo.y && p.y < hi.y && p.z > lo.z && p.z < hi.z; };
   auto cellInside = [&](glm::ivec3 c, int& part)
   {
      const glm::vec3 centre{
         0.5f * (lattice[0][c.x] + lattice[0][c.x + 1]),
         0.5f * (lattice[1][c.y] + lattice[1][c.y + 1]),
         0.5f * (lattice[2][c.z] + lattice[2][c.z + 1])
      };
      const bool inA = inside(centre, minA, maxA);
      const bool inB = inside(centre, minB, maxB);
      part = (inB && !inA) ? 1 : 0;
      return inA || inB;
   };
   auto valid = [&](glm::ivec3 c) { return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < cells.x && c.y < cells.y && c.z < cells.z; };

   for (int x = 0; x < cells.x; ++x)
   {
      for (int y = 0; y < cells.y; ++y)
      {
         for (int z = 0; z < cells.z; ++z)
         {
            const glm::ivec3 c{x, y, z};
            int part = 0;
            if (!cellInside(c, part))
            {
               continue;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
               for (const int side : {-1, 1})
               {
                  glm::ivec3 next = c;
                  next[axis] += side;
                  int nextPart = 0;
                  if (valid(next) && cellInside(next, nextPart))
                  {
                     continue;
                  }
                  // The quad lies on the cell's face facing the outside, and it belongs to the cell's part.
                  const int plane = side > 0 ? c[axis] + 1 : c[axis];
                  const int b = (axis + 1) % 3;
                  const int d = (axis + 2) % 3;
                  auto corner = [&](int ib, int id)
                  {
                     glm::vec3 p{};
                     p[axis] = lattice[axis][plane];
                     p[b] = lattice[b][ib];
                     p[d] = lattice[d][id];
                     return build.vertex(p);
                  };
                  build.quad(part, corner(c[b], c[d]), corner(c[b] + 1, c[d]), corner(c[b] + 1, c[d] + 1), corner(c[b], c[d] + 1));
               }
            }
         }
      }
   }

   orientConsistently(layout.mesh);

   // The crease: edges that have a part-0 face on one side and a part-1 face on the other.
   std::map<Edge, std::vector<int>> partsByEdge;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      for (int i = 0; i < 4; ++i)
      {
         partsByEdge[undirected(layout.mesh.faces[f].corners[i], layout.mesh.faces[f].corners[(i + 1) % 4])].push_back(layout.facePart[f]);
      }
   }
   int crease = 0;
   for (const auto& [edge, parts] : partsByEdge)
   {
      if (parts.size() == 2 && parts[0] != parts[1])
      {
         ++crease;
      }
   }
   layout.seamCounts = {crease};
   return layout;
}

Layout sphereWithCylinder(float sphereRadius, float cylinderRadius, float offset, float height, float targetEdge)
{
   constexpr int spherePart = 0;
   constexpr int cylinderPart = 1;
   constexpr int measuringPoints = 256;

   Layout layout;
   const float farthest = std::abs(offset) + cylinderRadius;
   const float nearest = std::max(0.0f, std::abs(offset) - cylinderRadius);
   const float seamTop = std::sqrt(std::max(0.0f, sphereRadius * sphereRadius - nearest * nearest));
   if ((farthest >= sphereRadius) || (height <= seamTop))
   {
      return layout;
   }

   const auto seamPoints = [&](int count)
   {
      std::vector<glm::vec3> points;
      for (int k = 0; k < count; ++k)
      {
         const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(count);
         const float x = offset + cylinderRadius * std::cos(angle);
         const float y = cylinderRadius * std::sin(angle);
         points.emplace_back(x, y, std::sqrt(sphereRadius * sphereRadius - x * x - y * y));
      }
      return points;
   };

   // The one count both parts use, from the seam's true length: a multiple of four, so that the cap stays symmetric.
   const auto seam = seamPoints(4 * segmentsFor(0.25f * loopLength(seamPoints(measuringPoints)), targetEdge));

   Builder build(layout);
   appendHoledSphere(build, spherePart, {{0.0f, 0.0f, 0.0f}, sphereRadius}, seam, glm::normalize(loopCentre(seam)), targetEdge);

   std::vector<glm::vec3> rim;
   float averageLength = 0.0f;
   for (const auto& p : seam)
   {
      rim.emplace_back(p.x, p.y, height);
      averageLength += (height - p.z) / static_cast<float>(seam.size());
   }
   const int rows = segmentsFor(averageLength, targetEdge);
   const auto tubeVertex = [&](std::size_t k, int row)
   {
      const std::size_t column = k % seam.size();
      return build.vertex(glm::mix(seam[column], rim[column], static_cast<float>(row) / static_cast<float>(rows)));
   };
   for (std::size_t k = 0; k < seam.size(); ++k)
   {
      for (int row = 0; row < rows; ++row)
      {
         build.quad(cylinderPart, tubeVertex(k, row), tubeVertex(k + 1, row), tubeVertex(k + 1, row + 1), tubeVertex(k, row + 1));
      }
   }
   append(build, cylinderPart, flatDisc(rim));

   orientConsistently(layout.mesh);
   layout.seamCounts = {static_cast<int>(seam.size())};
   return layout;
}

Layout unionOfThreeSpheres(const std::array<Sphere, 3>& spheres, float targetEdge)
{
   Layout layout;
   const auto junctions = commonPoints(spheres);
   if (!junctions)
   {
      return layout;
   }
   std::array<glm::vec3, 3> covered{};
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      const auto direction = coveredDirection(spheres[s], spheres[(s + 1) % 3], spheres[(s + 2) % 3]);
      if (!direction)
      {
         return layout;
      }
      covered[s] = *direction;
   }

   // Seam s joins sphere s with the next one.
   std::vector<SeamArc> arcs;
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      arcs.emplace_back(spheres[s], spheres[(s + 1) % 3], spheres[(s + 2) % 3], (*junctions)[0], (*junctions)[1]);
   }
   const auto counts = countsForJunction(arcs, targetEdge);
   std::array<std::vector<glm::vec3>, 3> seams;
   for (std::size_t s = 0; s < seams.size(); ++s)
   {
      seams[s] = arcs[s].points(counts[s]);
   }

   Builder build(layout);
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      // Down the seam with the next sphere and back up the seam with the previous one, each junction once.
      const auto& down = seams[s];
      const auto& up = seams[(s + 2) % 3];
      std::vector<glm::vec3> loop(down.begin(), down.end() - 1);
      loop.insert(loop.end(), up.rbegin(), up.rend() - 1);
      appendHoledSphere(build, static_cast<int>(s), spheres[s], loop, covered[s], targetEdge);
   }

   orientConsistently(layout.mesh);
   layout.seamCounts.assign(counts.begin(), counts.end());
   return layout;
}
}  // namespace seamproto
