#ifndef SURFACEMAPEDITING_H
#define SURFACEMAPEDITING_H

#include <glm/vec2.hpp>

#include "editor/editorcontext.h"
#include "gpu/viewportrenderer.h"

/// \brief editing a Surface Map modifier (core/surfacemap.h) in the editor: its section in the Properties panel and its
/// gizmo in the viewport, which the Move, Rotate and Scale tools drag like 3ds Max's UVW Map gizmo.
namespace surfacemapediting
{
/// \brief puts a newly added Surface Map's gizmo around the object's measured box.
void fitToObject(EditorContext& context, const SceneObject& object, NodeInstance& map);

/// \brief the buttons under a Surface Map's values: Edit gizmo and Fit to shape. Sets context.surface_map_gizmo while
/// the gizmo is being edited.
void drawSection(EditorContext& context, SceneObject& object, int modifier_index);

/// \brief while a Surface Map's gizmo is edited: draws its box and lets the current tool move, turn or scale it, the
/// pattern following live. Returns true when it took over the viewport's gizmo, and sets hovered when the mouse is
/// over a handle.
bool drawGizmo(EditorContext& context, const ViewportCamera& camera, const glm::vec2& origin, const glm::vec2& size, bool& hovered);
}  // namespace surfacemapediting

#endif  // SURFACEMAPEDITING_H
