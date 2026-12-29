#ifndef BEAMMESH_H
#define BEAMMESH_H

#include <optional>

#include "core/partvalues.h"
#include "core/retopology.h"

// The library's beams and gusset plates as quads, found by machinePartMesh() in core/machinemesh.h.

std::optional<PolygonMesh> slotProfileMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> beamMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> boxSectionMesh(const PartValues& values, int wanted);
std::optional<PolygonMesh> gussetMesh(const PartValues& values, int wanted);

#endif  // BEAMMESH_H
