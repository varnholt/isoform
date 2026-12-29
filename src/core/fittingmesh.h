#ifndef FITTINGMESH_H
#define FITTINGMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's hose fitting and pressure gauge as quads, found by machinePartMesh() in core/machinemesh.h.

std::optional<PolygonMesh> hoseFittingMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> pressureGaugeMesh(const PartValues& values, int wanted);

#endif  // FITTINGMESH_H
