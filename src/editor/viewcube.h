#ifndef VIEWCUBE_H
#define VIEWCUBE_H

#include <glm/vec2.hpp>

struct OrbitCamera;

/// \brief the view cube in the corner of a view: click a face to look at it, drag to orbit.
namespace viewcube
{
/// \brief draws the cube and handles its clicks and drags. Sets dragged while the cube is being dragged.
void draw(OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size, bool& dragged);
}  // namespace viewcube

#endif  // VIEWCUBE_H
