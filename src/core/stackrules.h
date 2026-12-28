#ifndef STACKRULES_H
#define STACKRULES_H

#include <string>

#include "core/scene.h"

/// \brief what the modifiers at a stack position work on.
enum class StackSpace
{
   Profile2d,  //!< below the lift of a profile shape: 2D modifiers only
   Solid3d,    //!< a solid shape, a group, or above the lift: 3D modifiers and nothing that lifts
};

/// \brief returns the stack index of the first modifier that lifts a profile into a solid (Extrude, Revolve, Sweep),
/// switched off or not, so the 2D/3D split does not jump when it is toggled; -1 when there is none.
int liftIndex(const SceneObject& object, const NodeLibrary& library);

/// \brief returns the space at an insert position of an object's stack (0 = directly on the shape, size = on top).
StackSpace spaceAt(const SceneObject& object, const NodeLibrary& library, int position);

/// \brief returns true when the modifier may be inserted at that position: 2D modifiers below the lift of a profile,
/// a lift only on a profile shape that has none yet, 3D modifiers everywhere else.
bool canInsertModifier(const SceneObject& object, const NodeLibrary& library, const NodeType& modifier, int position);

/// \brief returns what is wrong with an object's stack in plain words, empty when it is fine
/// (e.g. "A 2D profile needs an Extrude, Revolve or Sweep modifier to become a solid.").
std::string stackProblem(const SceneObject& object, const NodeLibrary& library);

#endif  // STACKRULES_H
