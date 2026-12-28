#ifndef FASTENERMESH_H
#define FASTENERMESH_H

#include <optional>
#include <string_view>

#include "core/retopology.h"
#include "core/scene.h"

/// \brief returns true for the metric parts of the library that have a planned mesh.
bool isFastener(std::string_view type_id);

/// \brief returns the largest radius of a metric part, to choose its segment count.
std::optional<float> fastenerRadius(const SceneObject& part);

/// \brief builds a metric part (screw, bolt, nut, washer) out of quads only: rings around the axis, one strip per
/// thread flank, and hexagons whose corners lie on vertices. The shapes match library/primitives and
/// shaders/fasteners.glsl. Returns nothing for other parts and for parts with modifiers.
/// \param segments wanted vertices per ring; rounded to a multiple of twelve
std::optional<PolygonMesh> fastenerMesh(const SceneObject& part, int segments);

#endif  // FASTENERMESH_H
