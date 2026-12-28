#ifndef SURFACEMAP_H
#define SURFACEMAP_H

#include <glm/mat4x4.hpp>
#include <optional>
#include <string>

#include "core/bounds.h"
#include "core/scene.h"

/// \brief the Surface Map modifier (library/modifiers/surface_map.glsl): how patterns that follow a shape's surface lie
/// on it, like 3ds Max's UVW Map. Its gizmo is a box in the shape's own space.
namespace surfacemap
{
constexpr auto node_id = "surface_map";

/// \brief the mapping modes, in the order of the node's Mapping choices.
enum class Mode
{
   FromShape,
   Planar,
   Box,
   Cylinder,
   Sphere,
   AlongCurve,
   AlongSkeletonLimb,
   BoxBySurface,
};

/// \brief the name of a mode as the CLI takes it (from_shape, planar, ...), and back; unknown names give nothing.
const char* modeName(Mode mode);
std::optional<Mode> modeFromName(const std::string& name);

/// \brief true for modes laid out by the gizmo (Planar to Along curve, and Box (by surface)); the others follow the shape's own parts.
bool usesGizmo(Mode mode);

/// \brief the mode a Surface Map instance is set to.
Mode modeOf(const NodeType& type, const NodeInstance& map);

/// \brief true when the artist moved the Surface Map's seams: another mapping mode, or the pattern turned or moved
/// round the part. Auto Unwrap keeps such seams where they are.
bool placesSeamsByHand(const NodeType& type, const NodeInstance& map);

/// \brief true when the type is a Surface Map (it has a gizmo).
bool isSurfaceMap(const NodeType& type);

/// \brief the gizmo as a matrix in the shape's space: a cube from -1 to 1 scaled to half the gizmo size, turned and
/// placed as the gizmo is.
glm::mat4 gizmoMatrix(const NodeType& type, const NodeInstance& map);

/// \brief sets the gizmo's position, rotation and size from such a matrix.
void setGizmoMatrix(const NodeType& type, NodeInstance& map, const glm::mat4& matrix);

/// \brief puts the gizmo around a box in the shape's space, unturned.
void fitGizmo(const NodeType& type, NodeInstance& map, const Bounds& shape_box);

/// \brief the map's fix of a part, added (neutral) when the part has none yet.
SurfacePartFix& partFix(NodeInstance& map, int part);

/// \brief the box around a world box as seen in an object's own space (the corners taken back through its matrix).
Bounds boxInObjectSpace(const Bounds& world_box, const glm::mat4& object_to_world);
}  // namespace surfacemap

#endif  // SURFACEMAP_H
