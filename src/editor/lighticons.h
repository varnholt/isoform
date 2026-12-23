#ifndef LIGHTICONS_H
#define LIGHTICONS_H

#include <glm/vec2.hpp>

struct EditorContext;
struct OrbitCamera;

/// \brief light icons in the viewport: lights show where they stand, with a line for the way they shine.
namespace lighticons
{
/// \brief draws the icons and handles clicking them to select the light.
void draw(EditorContext& context, const OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size);
}  // namespace lighticons

#endif  // LIGHTICONS_H
