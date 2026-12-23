#ifndef PROFILEPLANE_H
#define PROFILEPLANE_H

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

/// \brief the plane a 2D profile is drawn on, as the 3ds Max viewports offer it: flat on the ground (XY), upright
/// facing the Front view (XZ) or upright facing the Left view (YZ). It is the object's rotation, so it stays editable.
namespace profileplane
{
enum class Plane
{
   XY,
   XZ,
   YZ,
   Custom,  //!< any other rotation
};

/// \brief returns the rotation (degrees, X then Y then Z) that puts a profile on the plane. On XZ and YZ the
/// profile's x runs to the right and its y up as the Front and Left views show them; Extrude grows towards the viewer.
glm::vec3 rotationFor(Plane plane);

/// \brief returns the axes of the plane in world space, for working in profile coordinates while the object is placed.
glm::mat3 basisFor(Plane plane);

/// \brief returns the plane a rotation puts a profile on, judged by the way its face points; Custom when tilted.
Plane planeOf(const glm::vec3& rotation_degrees);

/// \brief draws the XY, XZ and YZ buttons on one labelled row, the current one highlighted; returns true and sets
/// plane when one was clicked.
bool drawChoice(const char* label, Plane& plane);
}  // namespace profileplane

#endif  // PROFILEPLANE_H
