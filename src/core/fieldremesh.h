#pragma once
#include <cstddef>
#include <stop_token>
#include <vector>
#include "core/marchingtetrahedra.h"
#include "core/mesh.h"

struct FieldRemeshSettings
{
   float crease = 40.f;      //!< dihedral angle in degrees that makes an edge part of a feature line
   float deviation = 0.25f;  //!< millimetres a moved vertex's triangles may lie off the surface
   size_t budget = 0;        //!< the result keeps at most this many triangles
};

struct FieldRemeshReport
{
   size_t splits = 0;     //!< edges split to sample the field finely
   size_t collapses = 0;  //!< vertices merged into their lattice point
   size_t flips = 0;      //!< edges turned to follow the lattice
   size_t snapped = 0;    //!< vertices moved onto their lattice point
};

/// \brief rebuilds the surface between feature lines and the rows around openings as a grid of quads that
/// follows a smooth cross field. The field runs along feature lines and the outer rims of the rows; each
/// free vertex then belongs to one point of a square lattice aligned with it. The surface is first refined
/// so the lattice is sampled finely, then vertices of the same lattice point merge, vertices move onto
/// their point and edges turn to join neighbouring points, so pairs of triangles form quads along the field.
/// Lattice spacing follows the current edge lengths, graded so face sizes change gradually, and is scaled
/// so the result keeps about as many triangles as before, never more than `budget`; up to three attempts
/// correct the scale. Vertices marked in `fixed` never move; vertices on feature lines only slide along
/// straight stretches of their line, and merge along it where the lattice has fewer points. Every step is a local edge split, merge or turn
/// that keeps the surface closed; a step that would fold a triangle or leave the surface by more than `deviation` is skipped. The surface
/// stays unchanged if no attempt fits the budget or `stop` is requested.
FieldRemeshReport remeshAlongField(
   Mesh& mesh,
   const DistanceGrid& grid,
   const std::vector<bool>& fixed,
   const FieldRemeshSettings& settings,
   std::stop_token stop = {}
);
