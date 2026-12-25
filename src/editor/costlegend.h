#ifndef COSTLEGEND_H
#define COSTLEGEND_H

#include <glm/vec2.hpp>
#include <vector>

#include "editor/editorcontext.h"
#include "gpu/rendercost.h"

/// \brief the box in the viewport's corner while the render cost heat map shows: what the colours mean, the parts
/// that take the most time, and a button that turns the heat map off again.
namespace costlegend
{
void draw(EditorContext& context, const std::vector<PartCost>& parts, const glm::vec2& origin, const glm::vec2& size);
}  // namespace costlegend

#endif  // COSTLEGEND_H
