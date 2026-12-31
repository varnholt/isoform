#ifndef LIGHTPLACEMENT_H
#define LIGHTPLACEMENT_H

#include "core/bounds.h"
#include "core/scene.h"

/// \brief where a new light goes.
namespace lightplacement
{
/// \brief places a light in front of the subject, above it and a little to the side, aimed at its middle, so the sides
/// seen from the front are lit too. The distance follows the subject's size, and the light's range reaches past it.
void aimAt(SceneObject& light, const Bounds& subject);
}  // namespace lightplacement

#endif  // LIGHTPLACEMENT_H
