#pragma once
#include <optional>
#include <vector>
#include "core/marchingtetrahedra.h"
#include "core/retopology.h"
#include "core/solidfield.h"

/// \brief a closed quad mesh and the distance fields of the parts it was made from.
struct WeldPiece
{
   int id = 0;  //!< the object that leads the piece; a welded piece keeps the id of its largest member
   PolygonMesh mesh;
   SolidField field;  //!< the piece's surface is where this is zero
};

/// \brief how two pieces combine: everything inside either, or only what lies inside both. Taking b out of a is
/// intersecting a with b's complement.
enum class Join
{
   Unite,
   Intersect
};

/// \brief joins two closed pieces that overlap into one closed mesh. The faces of each piece that lie inside the
/// other, or closer to it than about a third of a quad, are removed; the openings left behind are bridged by two
/// rows of quads that meet on the line where the two surfaces cross, so the crease between them stays sharp.
/// Where the openings have different numbers of corners, the rows take a triangle per missing corner.
///
/// Intersected, each piece keeps the faces well inside the other, and the volume check is left out.
///
/// Returns nothing if the pieces do not overlap, or if the join is not simple: each opening must pair with one
/// opening on the other piece, and the result must be closed and well shaped with no face turned over.
std::optional<PolygonMesh> weldOverlap(const WeldPiece& a, const WeldPiece& b, Join join = Join::Unite);

/// \brief joins two closed pieces like weldOverlap, but with the crease rounded off (Blend::Smooth) or bevelled
/// (Blend::Chamfer) `radius` wide, matching the smooth and chamfer operations. Each piece loses the faces where
/// the blended surface leaves it, about `radius` plus a third of a quad around the crossing; the band between the
/// two openings is filled with rows of quads running around parallel to the crossing, at least two rows and about
/// one per quad of the finer piece across, every new corner placed on the blended surface. A bevel comes out as
/// flat rows.
///
/// A union whose blend is at least about a quad of the finer piece wide, or whose pieces share a flush surface (the
/// tops of a D-pad), is first welded sharp and then has every corner moved onto the blended surface, so the quads
/// already there run on over the fillet and the shared surface lifts where the blend lifts it; if that fails, it is
/// joined with a band as above.
///
/// Take b out of a by passing complement(b) and Join::Intersect. Sharp blends, or a radius of zero, weld as
/// weldOverlap does. Returns nothing when the join is not simple, as weldOverlap does; the volume check is left
/// out, since a fillet or bevel adds or removes material on purpose. The joined piece's field is joinedField().
std::optional<PolygonMesh> blendOverlap(const WeldPiece& a, const WeldPiece& b, Join join, Blend blend, float radius);

/// \brief the distance field of a joined piece: united or intersected, with the same blend as the join.
SolidField joinedField(const SolidField& a, const SolidField& b, Join join, Blend blend = Blend::Sharp, float radius = 0.f);

/// \brief b turned inside out, for taking b out of a piece: its faces wound the other way and its field negated.
WeldPiece complement(const WeldPiece& b);

/// \brief welds every pair of overlapping pieces into one, as long as the total stays within `budget` runtime
/// triangles. Pieces that touch nothing, or whose join is not simple, stay as they are.
void weldPieces(std::vector<WeldPiece>& pieces, size_t budget);
