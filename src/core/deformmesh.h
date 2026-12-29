#pragma once

#include <expected>
#include <string>

#include "core/retopology.h"
#include "core/scene.h"

// Exact quad meshes for shapes under deforming modifiers (Stretch, Taper, Twist, Bend, Round / Inflate, Shell).
// The shape is meshed without those modifiers, its quads are evened out to one size, and then each modifier's
// forward map moves the corners, bottom of the stack first: the shader pulls a query point back through the
// modifiers, so the mesh has to be pushed the other way.

/// \brief what deformedMesh made, in the object's local space (before its transform).
struct DeformedMesh
{
   PolygonMesh mesh;
   float largest_snap = 0;  //!< the farthest a corner moved onto the true surface after mapping; 0 without snapping
};

/// \brief true when the object is a shape whose enabled modifiers end in one or more that deformedMesh can map, with
/// none of them below a modifier it cannot (such as Extrude or Revolve, which stay with the shape's own mesh).
bool hasDeformingModifiers(const SceneObject& object);

/// \brief the quad mesh of a shape with deforming modifiers on top. `edge` is the quad size (0: keep the shape's own
/// quads); `segments` is passed to profileMesh for the undeformed shape. With `snap`, and when the undeformed shape
/// is one whose distance is known here (sphere, box, ellipsoid), every corner is finally moved along its normal onto
/// the zero set of the shader's field, which removes the small sag of straight edges on curved surfaces.
/// Fails when the shape has no exact mesh or a modifier cannot be mapped.
std::expected<DeformedMesh, std::string> deformedMesh(const SceneObject& object, float edge, int segments = 32, bool snap = true);
