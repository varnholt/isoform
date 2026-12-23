#pragma once
#include <cstddef>
#include <vector>
#include "core/marchingtetrahedra.h"
#include "core/mesh.h"

struct RegularizeSettings
{
   float crease = 40.f;      //!< dihedral angle in degrees that makes an edge part of a feature line
   float deviation = 0.25f;  //!< millimetres a changed edge or moved triangle may lie off the surface
   int passes = 12;
};

struct RegularizeReport
{
   size_t flips = 0;  //!< edges turned to the other diagonal of their two triangles
   size_t moves = 0;  //!< vertices moved along the surface
};

/// \brief evens out a reduced triangle surface so that it pairs into quads without fans. Reduction leaves
/// vertices where eight or more triangles meet beside ones with only four; turning the shared edge of two
/// nearly flat triangles moves one edge from the crowded vertices to the sparse ones, until most vertices
/// have six. Between turns, each vertex moves towards the middle of its neighbours along the surface.
/// Feature lines, vertices marked in `fixed` (the rows around openings) and edges between two fixed
/// vertices stay as they are; nothing moves farther off the surface than `deviation`. The number of
/// triangles does not change.
RegularizeReport
regularizeSurface(Mesh& mesh, const DistanceGrid& grid, const std::vector<bool>& fixed, const RegularizeSettings& settings);
