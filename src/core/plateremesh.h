#pragma once
#include <expected>
#include <string>
#include "core/marchingtetrahedra.h"
#include "core/mesh.h"
#include "core/quadremesh.h"
#include "core/retopology.h"
#include "core/stopflag.h"

/// \brief returns how thick a thin plate is (a car window, a splitter, a fin), in mm, or 0 when the surface is not
/// mostly such a plate. At up to 4000 surface points it walks inward to the middle of the part; a plate is as deep
/// there sideways as it is straight back, unlike a limb, and most of its surface must be like that.
double plateThickness(const Mesh& surface, const DistanceGrid& grid);

/// \brief remeshes a plate thinner than its quads the way an artist models one: quads on both faces, joined by one
/// row of quads round the rim. It thickens the plate to about one quad, which the quad remesher closes, then moves
/// every corner back by the same distance along the surface normal, and joins the rows that meet on the rim's edges.
/// `settings.budget` is for the thickened plate.
std::expected<PolygonMesh, std::string>
plateRemesh(const DistanceGrid& grid, double thickness, double quad, const QuadRemeshSettings& settings, StopToken stop = {});
