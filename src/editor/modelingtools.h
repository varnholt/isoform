#ifndef MODELINGTOOLS_H
#define MODELINGTOOLS_H

#include <glm/vec3.hpp>
#include <optional>

#include "editor/editorcontext.h"

namespace modelingtools
{
/// \brief id of the viewport tool that places the Create panel's chosen shape by dragging.
constexpr const char* create_tool_id = "create";

/// \brief id of the viewport tool that puts the selected object on the surface under the cursor.
constexpr const char* place_tool_id = "place";

/// \brief id of the viewport tool that measures between two surface points.
constexpr const char* measure_tool_id = "measure";

/// \brief puts a pattern of the Library on an object as relief and selects it. Without a shape under that id it adds a
/// sample that carries the pattern.
/// \return the id of the object with the pattern
int applyPattern(EditorContext& context, const NodeType& pattern, int object_id, const glm::vec3& world_position);

/// \brief creates a primitive, or a 2D profile together with an Extrude modifier so it is a solid right away.
/// \return the new object id, or 0 when it could not be created
int createObject(EditorContext& context, const NodeType& type, BooleanMode mode, const glm::vec3& world_position);

/// \brief creates what a click in the Create panel or Find makes. A cutter goes right through the middle of the selected
/// object, sized to fit; everything else goes to the focus point with its own size.
/// \return the new object id, or 0 when it could not be created
int createByClick(EditorContext& context, const NodeType& type, BooleanMode mode);

/// \brief a point on the surface under the cursor and the surface's outward normal there.
struct SurfaceHit
{
   glm::vec3 position{0.0f};
   glm::vec3 normal{0.0f, 0.0f, 1.0f};
};

/// \brief returns the surface point under the cursor with its normal, from the picked points around it; nothing off
/// the model or where the neighbours do not span a plane.
std::optional<SurfaceHit> surfaceHit(const ViewportInput& input);

}  // namespace modelingtools

#endif  // MODELINGTOOLS_H
