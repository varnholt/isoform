#ifndef PARTOBJECT_H
#define PARTOBJECT_H

#include <map>
#include <string>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief turns a new shape of a ready-made part into what the Library shows: the wanted parameter values and bare steel.
/// \param values parameter values by name; the others keep their defaults
void dressPart(SceneObject& object, const NodeLibrary& library, const std::map<std::string, float>& values = {});

/// \brief gives a plain shape the matte clay it has in pictures, light enough to read its form.
void dressClay(SceneObject& object, const NodeLibrary& library);

/// \brief puts a pattern of the Library on a shape as relief: a Pattern Displacement on top of its modifiers. One that is
/// already on top is replaced, so patterns can be tried one after the other. On a cylinder the pattern runs round it.
/// Only the side the pattern faces moves, so a plate keeps its width.
/// \return false for a group, which has no surface of its own
bool applyRelief(SceneObject& object, const NodeType& pattern, const NodeLibrary& library);

/// \brief tells why a pattern does not suit an object, as a sentence for the user; empty when it does.
std::string reliefProblem(const SceneObject& object);

/// \brief makes a steel plate with a cutter (a hole, a recess, a seam) in its top, as a group, so it cuts nothing else. The
/// cutter is the group's last member.
/// \param values parameter values of the cutter by name; the others keep their defaults
SceneObject cutterSample(Scene& scene, const NodeType& cutter, const NodeLibrary& library, const std::map<std::string, float>& values = {});

/// \brief makes a steel shape that shows a pattern: a plate, or a cylinder for a pattern that runs round by default.
SceneObject reliefSample(Scene& scene, const NodeType& pattern, const NodeLibrary& library);

#endif  // PARTOBJECT_H
