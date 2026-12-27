#ifndef SURFACECHECK_H
#define SURFACECHECK_H

#include "core/bounds.h"

/// \brief the surface checker of the viewport (shaders/viewport.glsl, SURFACE_CHECK): a checker that shows how
/// patterns lie on the shapes' surface coordinates.
namespace surfacecheck
{
/// \brief the side of a checker square that suits a model of this size: a round number (1, 2 or 5 times a power of
/// ten) millimetres, so about squares_across squares span the model's box.
float squareSizeFor(const Bounds& model);
}  // namespace surfacecheck

#endif  // SURFACECHECK_H
