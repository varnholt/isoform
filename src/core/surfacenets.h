#pragma once
#include "core/marchingtetrahedra.h"
#include "core/retopology.h"

// One vertex per surface cell and one quad around each sign-changing grid edge.
std::expected<PolygonMesh, std::string> surfaceNets(DistanceGrid grid, size_t* adjusted = nullptr);
