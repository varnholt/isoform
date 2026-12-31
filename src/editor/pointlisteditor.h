#ifndef POINTLISTEDITOR_H
#define POINTLISTEDITOR_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/parameter.h"
#include "editor/editorcontext.h"

/// \brief the Properties panel's table of an outline's points: x, y, smooth and corner rounding per point, buttons to add,
/// delete and reorder, and the button that starts Edit points in the viewport.
namespace pointlisteditor
{
/// \brief draws the list; returns true when a point changed this frame.
bool draw(EditorContext& context, const ParameterSpec& spec, std::vector<glm::vec3>& points);
}  // namespace pointlisteditor

#endif  // POINTLISTEDITOR_H
