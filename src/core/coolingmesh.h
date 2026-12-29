#ifndef COOLINGMESH_H
#define COOLINGMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's heat sink and fan as quads, found by machinePartMesh() in core/machinemesh.h.

float fanRadius(const PartValues& values);

std::optional<PolygonMesh> heatSinkMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> coolingFanMesh(const PartValues& values, int wanted);

#endif  // COOLINGMESH_H
