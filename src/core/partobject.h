#ifndef PARTOBJECT_H
#define PARTOBJECT_H

#include <map>
#include <string>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief turns a new shape of a ready-made part into what the Library shows: the wanted parameter values and bare steel.
/// \param values parameter values by name; the others keep their defaults
void dressPart(SceneObject& object, const NodeLibrary& library, const std::map<std::string, float>& values = {});

#endif  // PARTOBJECT_H
