#ifndef MODELINGTOOLS_H
#define MODELINGTOOLS_H

#include <glm/vec3.hpp>

#include "editor/editorcontext.h"

namespace modelingtools
{
/// \brief id of the viewport tool that places the Create panel's chosen shape by dragging.
constexpr const char* create_tool_id = "create";

/// \brief id of the viewport tool that measures between two surface points.
constexpr const char* measure_tool_id = "measure";

/// \brief creates a primitive, or a 2D profile together with an Extrude modifier so it is a solid right away.
/// \return the new object id, or 0 when it could not be created
int createObject(EditorContext& context, const NodeType& type, BooleanMode mode, const glm::vec3& world_position);

/// \brief returns where a new shape with default sizes goes so that it stands on a point instead of sinking into it.
glm::vec3 restingPosition(const NodeType& type, const glm::vec3& point);
}  // namespace modelingtools

#endif  // MODELINGTOOLS_H
