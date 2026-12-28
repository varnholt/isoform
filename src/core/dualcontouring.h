#ifndef DUALCONTOURING_H
#define DUALCONTOURING_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/marchingtetrahedra.h"
#include "core/mesh.h"

/// \brief turns a sampled distance field into a mesh with sharp edges and corners, by dual contouring.
///
/// The grid alone only says between which samples the surface lies; a mesh built from it cuts every sharp edge
/// into steps. Dual contouring also takes, for every grid edge the surface crosses, the exact crossing point and
/// the surface normal there. Each cell then gets the vertex that fits all the planes through its crossings best,
/// which lands on the edge line or corner where two or three faces meet.
///
/// Usage: crossingEdges() lists the grid edges the surface crosses, the caller measures each one exactly (the GPU
/// does this with the real distance function, see VolumeSampler::measureCrossings) and contour() builds the mesh.
namespace dualcontouring
{
/// \brief a grid edge the surface crosses: from lattice point `point` one step along `axis`. Lattice points run from
/// -1 to the grid size inclusive; the ones outside the grid read as outside, which closes shapes cut by the border.
struct GridEdge
{
   glm::ivec3 point{0};
   int axis = 0;
   glm::vec3 from{0.0f};  //!< world position of the lower end, millimetres
   glm::vec3 to{0.0f};    //!< world position of the upper end
   float from_value = 0.0f;
   float to_value = 0.0f;
   /// one end lies outside the grid, or is a sample the print repair turned inside (see printmesh): there is no real
   /// field to measure, see estimate()
   bool on_border = false;
};

/// \brief where the surface crosses an edge, and its outward unit normal there.
struct Crossing
{
   glm::vec3 position{0.0f};
   glm::vec3 normal{0.0f};
};

/// \brief returns every grid edge with inside at one end and outside at the other.
std::vector<GridEdge> crossingEdges(const DistanceGrid& grid);

/// \brief a crossing from the grid values alone: the linear guess between the two samples, and the edge's own
/// direction as the normal. Used for edges on the border and wherever a measured normal is unusable.
Crossing estimate(const GridEdge& edge);

/// \brief how contour() places the vertex of each cell.
struct Options
{
   /// Keep every vertex within half a cell of its own cell, and find the best point there instead of cutting the
   /// fit off. A vertex thrown a whole cell away folds the faces around it over each other, which a print file must
   /// never have; half a cell still reaches an edge or corner just past the cell.
   bool vertex_in_cell = false;
};

/// \brief where contour() put each vertex, for repairs that must stay near the cell: the cell (its lower lattice
/// point) and the average of the cell's crossings, a position that keeps the surface smooth.
struct VertexCells
{
   std::vector<glm::ivec3> cells;
   std::vector<glm::vec3> mass_points;
};

/// \brief builds the closed, outward-facing mesh; crossings[i] belongs to edges[i]. When placement is given, it
/// gets one entry per mesh vertex.
Mesh contour(
   const DistanceGrid& grid,
   const std::vector<GridEdge>& edges,
   const std::vector<Crossing>& crossings,
   const Options& options = {},
   VertexCells* placement = nullptr
);
}  // namespace dualcontouring

#endif  // DUALCONTOURING_H
