#pragma once
#include <cstddef>
#include "core/marchingtetrahedra.h"
#include "core/mesh.h"
#include "core/quadremesh.h"
#include "core/retopology.h"
#include "core/stopflag.h"

/// \brief a quad mesh after its thin parts were checked against the surface it was made from.
struct MendedQuads
{
   PolygonMesh mesh;
   size_t rebuilt = 0;    //!< separate parts that had collapsed and were remeshed on their own
   size_t removed = 0;    //!< torn-off remains taken out
   bool missing = false;  //!< a separate part has no mesh at all, as nothing usable was left of it
   bool lost = false;     //!< a thin part of the surface is missing from the mesh, or still damaged
};

/// \brief what to do with a collapsed part that is thinner than the samples of its surface are apart.
enum class BelowSampleStep
{
   Rebuild,
   LeaveOut  //!< for a whole model in one grid: such a part is often only loose strips of a plate, not worth the quads
};

/// \brief returns true when the mesh has most of the area and about the volume of the surface it stands for: it neither
/// collapsed nor lacks one of several copies.
bool keepsForm(const Mesh& surface, const PolygonMesh& mesh);

/// \brief repairs what quads much bigger than a part is thick do to it. The quad lattice pinches such a part (a wing,
/// a mirror, a splitter) and leaves closed scraps of it floating where it was.
///
/// The mesh is compared with `source`, one separate part of the surface at a time:
/// - A separate part that collapsed (it lost much of its area or volume, or fell into scraps) is remeshed on its own,
///   as a plate or with smaller quads, as long as the whole stays within `ceiling` runtime triangles.
///   When that is not enough for a good mesh, the best one stays, or none if it no longer resembles the part.
/// - Where one part of the surface came out in several pieces, the pieces much thinner than a quad are remains of
///   something the quads could not follow, and are removed. Thicker pieces are forms of their own and stay.
///
/// A mesh without such damage is returned as it is. The mesh is empty when nothing usable is left of the whole surface.
MendedQuads mendThinParts(
   const Mesh& source,
   const DistanceGrid& grid,
   PolygonMesh quads,
   const QuadRemeshSettings& settings,
   size_t ceiling,
   StopToken stop = {},
   BelowSampleStep below_step = BelowSampleStep::Rebuild
);
