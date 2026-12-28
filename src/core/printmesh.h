#ifndef PRINTMESH_H
#define PRINTMESH_H

#include <cstddef>
#include <vector>

#include "core/dualcontouring.h"
#include "core/mesh.h"

/// \brief builds the mesh for a print file: one closed solid that a slicer accepts as it is.
///
/// Dual contouring alone keeps sharp edges, but it can fold faces over each other, leave two sheets of surface
/// meeting along one edge, and leave small loose bits where a part is thinner than the grid.
///
/// crossingEdges() first thickens what is thinner than the grid: where two inside samples touch only across a
/// diagonal, the outside sample nearest to the surface between them turns inside. Then every cell holds a single
/// piece of surface, so every edge of the mesh has exactly two faces, and a thin blade stays one solid instead of
/// tearing into spikes and crumbs. contour() keeps every vertex near its own cell and then repairs what is left:
/// - Where two sheets meet at one edge or point, the shared vertex is split, so every edge has exactly two faces.
/// - Shells too small to print (enclosing less than a few cells) are dropped.
/// - Faces that still cross another face get their vertices pulled back towards a smooth position near the cell,
///   until no face crosses another one. Only the vertices of crossing faces move, so edges stay sharp elsewhere.
namespace printmesh
{
/// \brief what the repair changed, and what is left (both counts are 0 for a valid file).
struct Report
{
   std::size_t samples_filled = 0;  //!< outside samples turned inside to thicken parts thinner than the grid
   std::size_t vertices_split = 0;  //!< copies made where two sheets met at one edge or point
   std::size_t loose_shells_removed = 0;
   std::size_t vertices_moved = 0;      //!< vertices pulled back to undo crossing faces
   std::size_t crossing_triangles = 0;  //!< faces that still cross another one after the repair
   std::size_t open_edges = 0;          //!< edges without exactly one opposite neighbour after the repair
};

/// \brief thickens parts thinner than the grid (see above), then returns the grid edges the surface crosses, like
/// dualcontouring::crossingEdges(). Edges at a filled sample have no real crossing to measure: they are marked
/// on_border, so the crossing comes from the grid values alone.
std::vector<dualcontouring::GridEdge> crossingEdges(DistanceGrid& grid, Report* report = nullptr);

/// \brief contours the grid for printing and repairs the result; crossings[i] belongs to edges[i].
Mesh contour(
   const DistanceGrid& grid,
   const std::vector<dualcontouring::GridEdge>& edges,
   const std::vector<dualcontouring::Crossing>& crossings,
   Report* report = nullptr
);

/// \brief returns the number of triangles that cross another triangle of the mesh, as slicers and mesh repair tools
/// count them. Triangles that only share an edge or a corner do not cross, unless they lie folded onto each other.
std::size_t countCrossingTriangles(const Mesh& mesh);

/// \brief returns the number of separate pieces of surface, joined through shared vertices.
std::size_t countShells(const Mesh& mesh);

/// \brief returns the number of shells that enclose material; the others are hollow spaces inside a solid.
std::size_t countSolids(const Mesh& mesh);
}  // namespace printmesh

#endif  // PRINTMESH_H
