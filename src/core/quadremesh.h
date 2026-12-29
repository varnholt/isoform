#pragma once
#include <expected>
#include <string>
#include "core/marchingtetrahedra.h"
#include "core/mesh.h"
#include "core/retopology.h"
#include "core/stopflag.h"

struct QuadRemeshSettings
{
   size_t budget = 8000;  //!< runtime triangles the result may use: two per quad, one per triangle
   float crease = 40.f;   //!< dihedral angle in degrees above which an edge is a hard edge the quads follow
   int smoothing = 2;     //!< passes that even out the quads along the surface after extraction
   bool settle = true;    //!< move corners onto the hard edges and average heights the surface around them shows
};

/// \brief rebuilds a closed triangle surface as evenly sized quads that follow its form, after Jakob et al.,
/// "Instant Field-Aligned Meshes" (2015): a smooth cross field along the surface and its hard edges decides where
/// the quad edges run, and a quad lattice along that field decides where the corners go. The few faces the
/// lattice cannot close as quads stay triangles, joined into quads in pairs where the shapes allow. Corners are
/// then moved onto the sampled surface of `grid`, and what the extraction left open (narrow gaps between two
/// walls, for example) is closed with triangles; a spot that cannot be closed as it is is opened wider and closed
/// again, so it never costs the quads elsewhere.
///
/// The result is closed, consistently wound and within `settings.budget` runtime triangles, or an error says why
/// not. Quads are sized evenly over the whole surface, so details smaller than a quad are smoothed over.
std::expected<PolygonMesh, std::string>
quadRemesh(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, StopToken stop = {});

/// \brief splits every face into quads, one per corner (from its middle to the middles of the two edges at that
/// corner), and moves the new corners onto the sampled surface of `grid`: a mesh of quads only, with four times as
/// many quads as before and a corner joining three where a triangle was.
PolygonMesh splitIntoQuads(const PolygonMesh& mesh, const DistanceGrid& grid);

/// \brief returns true if both halves of the face have a usable shape and its diagonals give a normal, as the
/// OBJ export and the runtime triangulation need.
bool isWellShaped(const std::vector<glm::vec3>& positions, const PolygonFace& face);
