#ifndef MACHINEMESH_H
#define MACHINEMESH_H

#include <optional>
#include <string_view>

#include "core/retopology.h"
#include "core/scene.h"

/// \brief returns true for the turning parts and controls of the library that have a planned mesh.
bool isMachinePart(std::string_view type_id);

/// \brief returns the largest radius of a turning part or control, to choose its segment count.
std::optional<float> machinePartRadius(const SceneObject& part);

/// \brief builds a turning part (bearing, pulley, gear, spring) or a control (knob, button, switch) out of quads only.
/// The shapes match library/primitives and shaders/machineparts.glsl. Pieces that only touch or sit in each other, such
/// as a button's cap and its nut, are closed meshes of their own. Returns nothing for other parts, for parts with
/// modifiers and for values that leave no wall.
/// \param segments wanted vertices per ring; rounded to what the part needs
std::optional<PolygonMesh> machinePartMesh(const SceneObject& part, int segments);

#endif  // MACHINEMESH_H
