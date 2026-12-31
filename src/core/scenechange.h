#ifndef SCENECHANGE_H
#define SCENECHANGE_H

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief what the user did to a scene, told from how it was before; the editor's guide goes on by it.
namespace scenechange
{
enum class Change
{
   NewShape,
   Resized,
   Cut,  //!< a new shape that is cut away, or one that was added before and is cut away now
   Moved,
   Blended,  //!< the way a shape joins the others is another one
   Material,
   Light,  //!< a new light, or the sky
};

/// \brief returns true when the scene changed in that way. Any object counts.
bool happened(Change change, const Scene& before, const Scene& now, const NodeLibrary& library);
}  // namespace scenechange

#endif  // SCENECHANGE_H
