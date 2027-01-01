#ifndef MAINVALUES_H
#define MAINVALUES_H

#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief the values of a shape, pattern or modifier that are worth changing right after it was added.
struct MainValues
{
   NodeInstance* node = nullptr;  //!< inside the object they were asked for
   const NodeType* type = nullptr;
   std::vector<int> parameters;  //!< indices into type->parameters
   int left_out = 0;             //!< how many more values the node has
};

/// \brief returns the main values of an object: the first ones of its shape, as node files list the important ones first, and
/// the height a 2D profile is extruded to. For an object whose last modifier puts a pattern on it, those of the pattern and
/// how strongly it shows. Empty for groups, lights and shapes without values.
std::vector<MainValues> mainValues(SceneObject& object, const NodeLibrary& library);

#endif  // MAINVALUES_H
