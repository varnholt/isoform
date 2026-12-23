#pragma once
#include <cstddef>
#include <vector>
#include "core/marchingtetrahedra.h"

struct SupportLoopSettings
{
   float crease = 40.f;  //!< dihedral angle in degrees that makes an edge part of a feature line
   size_t budget = 0;    //!< the mesh may grow up to this many triangles
};

struct SupportLoopReport
{
   size_t loops = 0;        //!< closed feature lines found
   size_t strips = 0;       //!< sides that received a supporting strip
   size_t rejected = 0;     //!< sides left unchanged because a strip would not fit cleanly
   std::vector<bool> rows;  //!< per vertex of the result: true on the rims that got rows and on the rows
};

/// \brief gives every closed feature line (the rim of an opening, a bevel around a cutout) rows of quads
/// that follow it: a support row close to the rim, then rows that grow gradually wider and coarser until
/// they reach the surrounding mesh, another rim or the spacing of the surface around them. A row that
/// reaches the boundary ends there, so a narrow gap between two rims becomes a single row. Quads are
/// stored as triangle pairs sharing their shorter diagonal. A side keeps its old triangles when the rows
/// would cross another feature, fold over, leave the surface or exceed the budget. The mesh must be
/// closed and consistently wound.
SupportLoopReport addSupportLoops(Mesh& mesh, const DistanceGrid& grid, const SupportLoopSettings& settings);
