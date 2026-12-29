#ifndef PIPEMESH_H
#define PIPEMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's pipe fittings and the hand wheel as quads, found by machinePartMesh() in core/machinemesh.h.

std::optional<PolygonMesh> pipeElbowMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> pipeTeeMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> pipeFlangeMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> handWheelMesh(const PartValues& values, int wanted);

#endif  // PIPEMESH_H
