#ifndef PRINTCHECKPANEL_H
#define PRINTCHECKPANEL_H

#include <glm/vec2.hpp>

#include "editor/editorcontext.h"

/// \brief the box in the viewport's corner while View > Display > Print checks is on: what the colours mean, the two limits to
/// edit, and a button that turns the checks off again.
namespace printcheckpanel
{
void draw(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
}  // namespace printcheckpanel

#endif  // PRINTCHECKPANEL_H
