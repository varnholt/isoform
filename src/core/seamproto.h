#pragma once
#include <array>
#include <glm/vec3.hpp>
#include <vector>
#include "core/retopology.h"

/// \brief prototype: lays out quads for separate parts so that every shared seam carries one edge count, used on both sides.
namespace seamproto
{
struct Layout
{
   PolygonMesh mesh;             //!< all parts together, with positions welded along the seams
   std::vector<int> facePart;    //!< the part each face belongs to
   std::vector<int> seamCounts;  //!< the edge count chosen for each seam
};

struct Sphere
{
   glm::vec3 centre;
   float radius;
};

/// \brief a square plate with a round hole, and a cylinder cut through it (sharp cut). Parts: 0 is the plate, 1 the tube.
Layout plateWithCylinder(float halfSide, float thickness, float radius, float targetEdge);

/// \brief the union of two axis-aligned boxes with a sharp crease. Parts: 0 is box a outside b, 1 is box b outside a.
Layout unionOfBoxes(glm::vec3 minA, glm::vec3 maxA, glm::vec3 minB, glm::vec3 maxB, float targetEdge);

/// \brief a sphere around the origin, joined with a cylinder that leaves it upward. Parts: 0 is the sphere, 1 the cylinder.
///
/// The cylinder runs parallel to the z axis at x = offset and ends in a flat cap at z = height. With an offset the seam is
/// a curve in space, not a flat circle. The layout is empty when the cylinder does not leave the sphere through one closed
/// seam below its cap.
Layout sphereWithCylinder(float sphereRadius, float cylinderRadius, float offset, float height, float targetEdge);

/// \brief three overlapping spheres. Part i is what the other two leave of sphere i, and seam i joins it with the next one.
///
/// The three seams meet in two points. Each part has two seams around it, so the counts are all even or all odd. The layout
/// is empty when the spheres have no two points in common.
Layout unionOfThreeSpheres(const std::array<Sphere, 3>& spheres, float targetEdge);
}  // namespace seamproto
