#ifndef STRUCTUREMESH_H
#define STRUCTUREMESH_H

#include <optional>
#include <vector>

#include "core/retopology.h"

// The library's plates, brackets, clamps, hinges and handles as quads. machinePartMesh() in core/machinemesh.h finds them
// by the name of their node; `values` are the node's parameters in their order. `wanted` is the number of vertices
// round a hole or a bar.

std::optional<PolygonMesh> mountingPlateMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> angleBracketMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> channelBracketMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> pipeClampMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> hingeMesh(const std::vector<float>& values, int wanted);
std::optional<PolygonMesh> pullHandleMesh(const std::vector<float>& values, int wanted);

#endif  // STRUCTUREMESH_H
