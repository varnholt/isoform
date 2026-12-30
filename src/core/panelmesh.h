#ifndef PANELMESH_H
#define PANELMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's raised panel, vent plate and hatch as quads, found by machinePartMesh() in core/machinemesh.h.

std::optional<PolygonMesh> raisedPanelMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> ventPlateMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> accessHatchMesh(const PartValues& values, int wanted);

#endif  // PANELMESH_H
