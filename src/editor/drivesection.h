#ifndef DRIVESECTION_H
#define DRIVESECTION_H

struct EditorContext;
struct SceneObject;

/// \brief the Properties panel's "Turned by" section: which object turns this one, and wheels to add to it.
namespace drivesection
{
void draw(EditorContext& context, SceneObject& object);
}

#endif  // DRIVESECTION_H
