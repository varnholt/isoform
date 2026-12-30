#ifndef SCENEPIECES_H
#define SCENEPIECES_H

#include <vector>

#include "core/bounds.h"
#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief makes a scene smaller for measurements that need only some of it: a large scene can be too much for one
/// shader program. Objects are hidden, never changed.
namespace scenepieces
{
/// \brief hides what does not reach into a box and does not change the surface in there. Objects without a measured box
/// stay, and so do those that cut everything else to their own shape.
/// \param boxes measured boxes of the scene's objects; may miss some
void hideOutside(Scene& scene, const NodeLibrary& library, const ObjectBoundsMap& boxes, const Bounds& box);

/// \brief the objects that are added sharply, from the outside in: a group nothing bends or reshapes counts by its
/// members. The surface of the whole scene is that of all its pieces together, see keepOnly().
std::vector<int> separateAdditions(const Scene& scene, const NodeLibrary& library);

/// \brief leaves only the given ones of separateAdditions() in the scene, and what later objects cut from them or blend
/// into them.
void keepOnly(Scene& scene, const NodeLibrary& library, const std::vector<int>& additions);
}  // namespace scenepieces

#endif  // SCENEPIECES_H
