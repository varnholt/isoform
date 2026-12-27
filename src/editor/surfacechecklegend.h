#ifndef SURFACECHECKLEGEND_H
#define SURFACECHECKLEGEND_H

#include <glm/vec2.hpp>

#include "editor/editorcontext.h"

/// \brief the box in the viewport's corner while the surface checker shows: what the colours and lines mean, the size
/// of the squares, and a button that turns the checker off again.
namespace surfacechecklegend
{
/// \param square_mm the side of the squares the checker shows now
void draw(EditorContext& context, float square_mm, const glm::vec2& origin, const glm::vec2& size);
}  // namespace surfacechecklegend

#endif  // SURFACECHECKLEGEND_H
