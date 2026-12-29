#ifndef ELECTRICSMESH_H
#define ELECTRICSMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's switches, lamps, connectors and cable glands as quads, found by machinePartMesh() in core/machinemesh.h.

float lampRadius(const PartValues& values);
float glandRadius(const PartValues& values);

std::optional<PolygonMesh> rockerSwitchMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> indicatorLampMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> roundConnectorMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> usbPortMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> cableGlandMesh(const PartValues& values, int wanted);

#endif  // ELECTRICSMESH_H
