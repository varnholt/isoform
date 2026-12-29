#ifndef PARTBODIES_H
#define PARTBODIES_H

#include <functional>
#include <glm/glm.hpp>
#include <vector>

#include "core/partbuilder.h"
#include "core/retopology.h"

// Small closed bodies that several library parts are put together from.

/// \brief a round body from an outline of (radius, height) points that starts and ends on a flat face.
/// \param place moves each point from the body's own axis to its place in the part
PolygonMesh roundBody(const std::vector<glm::vec2>& outline, int segments, const std::function<glm::vec3(const glm::vec3&)>& place);

/// \brief a hexagon nut without a thread, chamfered on both sides.
PolygonMesh plainNut(float bore, float flats, float low, float high, int segments);

PolygonMesh boxMesh(const glm::vec3& centre, const glm::vec3& half);

/// \brief goes on from a ring of radius `wide` over a ball around (0, 0, middle) and closes it.
void closeWithDome(PartBuilder& builder, float wide, float ball, float middle);

#endif  // PARTBODIES_H
