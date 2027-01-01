#ifndef VALUECARD_H
#define VALUECARD_H

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>

#include "editor/editorcontext.h"

/// \brief a small card in the view, beside an object that was just added, with its main sizes: a new part can be given its
/// length or size at once instead of being scaled.
namespace valuecard
{
/// \brief opens the card for the selected object; it closes when something else is selected.
void openForSelection(EditorContext& context);

/// \brief draws the card, if it is open, beside its object in this view; call once per frame.
void draw(EditorContext& context, const glm::mat4& view_projection, const glm::vec2& origin, const glm::vec2& size);
}  // namespace valuecard

#endif  // VALUECARD_H
