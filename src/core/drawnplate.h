#ifndef DRAWNPLATE_H
#define DRAWNPLATE_H

#include <optional>
#include <string_view>

#include "core/retopology.h"
#include "core/scene.h"

/// \brief the library's plate with a drawn outline (library/primitives/raised_outline.glsl).
constexpr std::string_view drawn_plate = "raised_outline";

/// \brief returns the radius of the plate's widest bend, to choose its segment count; 0 if all its sides are straight.
float drawnPlateRadius(const NodeInstance& shape);

/// \brief builds the plate out of quads only: walls and bevel follow the outline, top and bottom are filled between its
/// corners. Returns nothing if the outline crosses itself or if the bevel is wider than the plate has room for.
/// \param segments wanted vertices on a full circle
std::optional<PolygonMesh> drawnPlateMesh(const NodeInstance& shape, int segments);

#endif  // DRAWNPLATE_H
