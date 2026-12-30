#ifndef ROPEMESH_H
#define ROPEMESH_H

#include <optional>
#include <vector>

#include "core/retopology.h"

// The library's chain and rope as quads. machinePartMesh() in core/machinemesh.h finds them by the name of their node;
// `values` are the node's parameters in their order, angles in degrees. `wanted` is the number of vertices round the
// wire of the chain, or round the rope.

std::optional<PolygonMesh> chainMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> ropeMesh(const std::vector<float>& values, int wanted);

#endif  // ROPEMESH_H
