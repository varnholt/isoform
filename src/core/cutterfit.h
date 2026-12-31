#ifndef CUTTERFIT_H
#define CUTTERFIT_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/bounds.h"
#include "core/nodetype.h"
#include "core/scene.h"

/// \brief sizes and places a new shape that is cut out of another one, so a single click makes a clean hole.
namespace cutterfit
{
/// \brief gives the cutter about a third of the target's width and, when it has a height, enough of it to go right
/// through. The other sizes keep their proportions.
/// \param lift the parameter that gives a 2D profile its height, or nullptr for a shape
/// \param taken where cutters already are; the first free place out of the middle and four beside it is used
/// \return where the cutter goes, in the space of the target's box. One without a height goes into the top.
glm::vec3 fit(NodeInstance& shape, const NodeType& type, const Bounds& target, float* lift, const std::vector<glm::vec3>& taken);
}  // namespace cutterfit

#endif  // CUTTERFIT_H
