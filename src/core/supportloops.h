#pragma once
#include <cstddef>
#include "core/marchingtetrahedra.h"

struct SupportLoopSettings
{
   float crease = 40.f;  //!< dihedral angle in degrees that makes an edge part of a feature line
   size_t budget = 0;    //!< the mesh may grow up to this many triangles
};

struct SupportLoopReport
{
   size_t loops = 0;     //!< closed feature lines found
   size_t strips = 0;    //!< sides that received a supporting strip
   size_t rejected = 0;  //!< sides left unchanged because a strip would not fit cleanly
};

/// \brief gives every closed feature line (the rim of an opening, a bevel around a cutout) a row of quads
/// that follows it, then joins that row to the existing mesh with an evenly spread transition, so the
/// rim no longer ends in fans of long triangles. Quads are stored as triangle pairs sharing their
/// shorter diagonal. A side keeps its old triangles when the strip would cross another feature,
/// fold over, leave the surface or exceed the budget. The mesh must be closed and consistently wound.
SupportLoopReport addSupportLoops(Mesh& mesh, const DistanceGrid& grid, const SupportLoopSettings& settings);
