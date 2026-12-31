#pragma once
#include <expected>
#include <string>

#include "core/mesh.h"
#include "core/quadremesh.h"
#include "core/retopology.h"

/// \brief lays out a closed surface as quads that start from its hard edges, with one edge count on both sides of each.
///
/// The result is closed, all quads, without folds, and within the budget. Otherwise the error says why there is none: not
/// every surface divides into pieces the layout can fill.
std::expected<PolygonMesh, std::string> seamRetopology(const Mesh& surface, const QuadRemeshSettings& settings);

/// \brief how well the faces of a mesh are shaped.
struct FaceQuality
{
   double cornerError = 0;     //!< the mean angle by which corners miss 90 degrees, weighted by area
   double badCornerError = 0;  //!< the angle that 95 of 100 corners stay within
   double poleShare = 0;       //!< the share of vertices with other than four edges
};

FaceQuality faceQuality(const PolygonMesh& mesh);
