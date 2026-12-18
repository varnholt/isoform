#ifndef OUTLINEEDITING_H
#define OUTLINEEDITING_H

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <vector>

#include "core/scene.h"

class EditorExtensions;

/// \brief editing the point list of a drawn 2D shape (the Outline profile), like a spline's vertices in 3ds Max.
namespace outlineediting
{
/// \brief id of the viewport tool that shows the points as handles: drag to move, click the outline to add.
constexpr const char* edit_points_tool_id = "edit_points";

/// \brief returns the object's editable point list (its shape has a points parameter), or nullptr.
std::vector<glm::vec3>* pointsOf(SceneObject* object, const NodeLibrary& library);

/// \brief returns the matrix from the profile plane (x, y, 0) to the object's own space: the XY plane for Extrude
/// (at the top when it is not tapered), the XZ half-plane at +X for Revolve and Helix Sweep, where x is the distance
/// from the axis.
glm::mat4 profileToObject(const SceneObject& object, const NodeLibrary& library);

/// \brief inserts a point after an index, halfway to the next one; returns its index, or -1 when the list is full.
int insertAfter(std::vector<glm::vec3>& points, int index);

/// \brief inserts a point at a position after an index; returns its index, or -1 when the list is full.
int insertAt(std::vector<glm::vec3>& points, int index, const glm::vec2& position);

/// \brief removes a point unless that would leave fewer than the minimum; returns true when removed.
bool remove(std::vector<glm::vec3>& points, int index);

/// \brief swaps a point with its neighbour (step -1 or +1); returns the point's new index.
int moveInOrder(std::vector<glm::vec3>& points, int index, int step);

/// \brief adds the Edit points viewport tool.
void addEditPointsTool(EditorExtensions& extensions);
}  // namespace outlineediting

#endif  // OUTLINEEDITING_H
