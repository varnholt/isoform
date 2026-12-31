#ifndef SHADOWBOXEDITING_H
#define SHADOWBOXEDITING_H

#include "core/scene.h"
#include "editor/editorcontext.h"

/// \brief the Properties panel's controls for a ShadowBox (core/shadowbox.h) and its silhouettes.
namespace shadowboxediting
{
/// \brief for a selected ShadowBox group: one button per silhouette that selects it and starts Edit points, and
/// Fit depths. Draws nothing for other objects.
void drawGroupSection(EditorContext& context, SceneObject& object);

/// \brief for a selected silhouette of a ShadowBox: which view to draw it in, and Fit depths. Draws nothing for
/// other objects.
void drawSilhouetteNote(EditorContext& context, const SceneObject& object);
}  // namespace shadowboxediting

#endif  // SHADOWBOXEDITING_H
