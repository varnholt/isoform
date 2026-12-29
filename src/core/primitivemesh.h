#pragma once
#include <expected>
#include <optional>
#include <string>
#include "core/retopology.h"
#include "core/scene.h"

// Exact quad meshes for primitives that are neither boxes nor plain turned outlines: the ones an artist builds from a
// few patches (an ellipsoid, a tube, a gengon, a cut sphere, a pyramid, an octahedron, a chain link, an arc). Each
// mesh lies on the primitive's surface as library/primitives/<type>.glsl draws it, in the primitive's own space, is
// closed and wound outward, and uses quads only, with no poles where the shape has no point.

/// \brief the exact mesh of `part` with about `segments` quads round its round outlines (a multiple of eight), an
/// error when its parameters describe no solid, or nothing when its kind has no mesh here.
std::optional<std::expected<PolygonMesh, std::string>> primitiveMesh(const SceneObject& part, int segments);
