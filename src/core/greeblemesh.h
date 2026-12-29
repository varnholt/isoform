#ifndef GREEBLEMESH_H
#define GREEBLEMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's recessed handle, thruster nozzle and sensor dome as quads, found by machinePartMesh() in core/machinemesh.h.

std::optional<PolygonMesh> recessedHandleMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> thrusterNozzleMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> sensorDomeMesh(const PartValues& values, int wanted);

#endif  // GREEBLEMESH_H
