#pragma once
#include <optional>
#include <vector>
#include "core/marchingtetrahedra.h"
#include "core/retopology.h"

/// \brief a closed quad mesh and the distance fields of the parts it was made from.
struct WeldPiece
{
   int id = 0;  //!< the object that leads the piece; a welded piece keeps the id of its largest member
   PolygonMesh mesh;
   std::vector<const DistanceGrid*> fields;  //!< the piece's surface is where the smallest of these is zero
};

/// \brief joins two closed pieces that overlap into one closed mesh. The faces of each piece that lie inside the
/// other, or closer to it than about a third of a quad, are removed; the openings left behind are bridged by two
/// rows of quads that meet on the line where the two surfaces cross, so the crease between them stays sharp.
/// Where the openings have different numbers of corners, the rows take a triangle per missing corner.
///
/// Returns nothing if the pieces do not overlap, or if the join is not simple: each opening must pair with one
/// opening on the other piece, and the result must be closed and well shaped with no face turned over.
std::optional<PolygonMesh> weldOverlap(const WeldPiece& a, const WeldPiece& b);

/// \brief welds every pair of overlapping pieces into one, as long as the total stays within `budget` runtime
/// triangles. Pieces that touch nothing, or whose join is not simple, stay as they are.
void weldPieces(std::vector<WeldPiece>& pieces, size_t budget);
