#ifndef PLACEMENT_H
#define PLACEMENT_H

#include <string>
#include <vector>

#include "core/bounds.h"
#include "core/nodelibrary.h"
#include "core/scatter.h"
#include "core/scene.h"

/// \brief puts objects on the ground: lets them drop until they touch what lies below, and scatters copies over a
/// surface. Works on the real shapes with their modifiers, measured on the GPU, not on their boxes. Needs a current
/// OpenGL context with loaded functions.
namespace placement
{
/// \brief what happened to one dropped object.
struct Drop
{
   int object_id = 0;
   float moved_mm = 0.0f;  //!< along Z, negative downwards
   bool on_floor = false;  //!< nothing was below it, so it rests on the floor, z = 0
};

/// \brief moves each object straight down (or up, out of something it sits in) until it touches what is below: the
/// visible objects that are not dropped, and those dropped before it. The lowest goes first, so a stack stays a stack.
/// A group moves as one. Without anything below, the floor at z = 0 holds it. An object with a position animation has
/// its whole motion moved. The scene is left as it was when this fails.
/// \param sink_mm how deep the objects end up in the ground
/// \param bounds measured boxes of the scene's objects, which make this faster; may be null
bool dropToGround(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& object_ids,
   float sink_mm,
   const ObjectBoundsMap* bounds,
   std::vector<Drop>& drops,
   std::string& error
);

/// \brief finds places for copies of the sources on the upper side of the target, each touching the ground, and adds
/// them to the scene (scatter::insertCopies). Fewer copies than asked for are made when no more fit.
/// \return the id of the new group; 0 with the reason in \p error when nothing was placed
int scatterOver(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& source_ids,
   int target_id,
   scatter::Settings settings,
   const ObjectBoundsMap* bounds,
   int& placed,
   std::string& error
);
/// \brief like scatterOver, but makes one field (scatter::insertField) that repeats the sources by formula, without a limit
/// on their number. The ground is measured once, at evenly spaced points: the field lies on these heights and does not
/// follow the target when that changes later.
/// \param copies about how many copies the field shows
/// \param notes what the field could not do as asked; empty when all is well
int scatterField(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& source_ids,
   int target_id,
   scatter::Settings settings,
   const ObjectBoundsMap* bounds,
   int& copies,
   std::string& notes,
   std::string& error
);
}  // namespace placement

#endif  // PLACEMENT_H
