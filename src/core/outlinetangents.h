#ifndef OUTLINETANGENTS_H
#define OUTLINETANGENTS_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <vector>

/// \brief tangent handles on the points of an Outline profile, as on a Bezier vertex in 3ds Max or Illustrator.
///
/// The point list stores Bezier edges as handle entries between two points (outlinecurve::handle). A point owns a
/// handle when the edge next to it is cubic: the handle right after it (outgoing) or right before it (incoming).
/// Dragging an owned handle sets the direction the outline leaves or arrives in. A point with tangent handles that is
/// marked smooth keeps its two handles in line, so the outline passes through it without a kink; unmarked, the handles
/// move on their own (a Bezier corner). The rounding of such a point is not used, so smooth costs nothing there.
namespace outlinetangents
{
/// \brief returns true when the point at index is not a handle and has a handle next to it.
bool hasTangents(const std::vector<glm::vec3>& points, int index);

/// \brief returns the handle the point at index owns on one side (+1 outgoing, -1 incoming), or -1 when that edge
/// is not cubic.
int ownHandle(const std::vector<glm::vec3>& points, int index, int side);

/// \brief gives the point at index two tangent handles in line, along the direction the outline runs there; the
/// edges next to it become cubic Bezier edges. Returns the point's new index, or -1 when the list
/// has no room for the handles.
int addTangents(std::vector<glm::vec3>& points, int index);

/// \brief removes the handles the point at index owns and makes it a sharp corner. Its edges turn straight, unless the
/// point at the other end is smooth with a handle of its own: that handle stays. Returns the point's new index.
int removeTangents(std::vector<glm::vec3>& points, int index);

/// \brief turns the two owned handles of the point at index into one line through it, keeping their lengths.
void alignTangents(std::vector<glm::vec3>& points, int index);

/// \brief after the handle at index moved: when its point is smooth, turns the point's other handle to stay in line.
void followHandle(std::vector<glm::vec3>& points, int index);

/// \brief moves the point at index to position and its owned handles with it, so the curve keeps its shape there.
void movePoint(std::vector<glm::vec3>& points, int index, const glm::vec2& position);
}  // namespace outlinetangents

#endif  // OUTLINETANGENTS_H
