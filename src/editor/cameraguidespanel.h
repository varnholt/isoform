#ifndef CAMERAGUIDESPANEL_H
#define CAMERAGUIDESPANEL_H

#include <glm/vec2.hpp>

#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"

/// \brief the camera guides over the 3D view (View > Display > Camera guides): the frame of a 16:9 picture with composition lines
/// and a size reference, and a panel beside Properties that chooses them and places the selected object in the picture.
namespace cameraguidespanel
{
/// \brief draws the guides over a viewport and their panel, which is left out while the viewport is maximized, and applies what the panel
/// changes to its camera.
void draw(EditorContext& context, OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size);
}  // namespace cameraguidespanel

#endif  // CAMERAGUIDESPANEL_H
