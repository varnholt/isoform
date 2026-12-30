#pragma once
#include <functional>

#include "core/retopology.h"

/// \brief splits the faces of a closed mesh so no edge is much longer than `edge`, keeping its quads quads: opposite
/// sides of a quad take the same number of splits, so the count runs along a whole row of quads (an edge ring) and is
/// the most any edge of that ring needs. A quad becomes a grid of quads filled in between its four sides; the three
/// sides of a triangle split alike and it becomes a grid of triangles. New corners lie on the old faces: exact for
/// flat and straight-sided faces, close enough on curved ones whose rings already have about this edge length.
PolygonMesh refineToEdgeLength(const PolygonMesh& mesh, float edge);

/// \brief the same splitting with the count chosen per edge: `pieces(a, b)` says into how many pieces the edge
/// between corners a and b should be cut, and every edge of its ring is cut into the most any of them asks for.
PolygonMesh refineEdges(const PolygonMesh& mesh, const std::function<int(uint32_t, uint32_t)>& pieces);
