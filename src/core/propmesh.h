#ifndef PROPMESH_H
#define PROPMESH_H

#include <optional>
#include <vector>

#include "core/retopology.h"

// The library's boards, staves, hoops, straps, corner guards, chain and rope as quads. machinePartMesh() in
// core/machinemesh.h finds them by the name of their node; `values` are the node's parameters in their order, angles in
// degrees. `wanted` is the number of vertices round the part, or round the wire of the chain and the rope.

std::optional<PolygonMesh> boardsMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> stavesMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> hoopMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> strapMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> cornerGuardMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> chainMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> ropeMesh(const std::vector<float>& values, int wanted);

#endif  // PROPMESH_H
