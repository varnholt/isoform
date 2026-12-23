#ifndef GPU_CHECKS_MESHCHECKS_H
#define GPU_CHECKS_MESHCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
bool checkVolumeSlabs(const CheckContext& context);
bool checkMesh(const CheckContext& context);
// Twist shrinks distances far from its axis; the measured box must still be close to the real object and hold every
// inside sample of a fine reference grid.
bool checkTwistBounds(const CheckContext& context);
// Outlines, extruded, sampled at their mid height. A U of corners: signs inside the arms and in the notch, the
// exact distances there, a rounded convex corner (outside between arc and corner) and a rounded concave one (inside
// there). A leaf of smooth points with a sharp tip and a rounded corner: the outline passes through every smooth
// point. Every sample of both must match the CPU outline the editor draws (src/core/outlinecurve.cpp), and
// neighbouring samples never differ by more than their spacing, so marching can trust the distance. The points run
// one way, then the other: the order must not matter.
bool checkOutlineDistances(const CheckContext& context);
// A skeleton with a root, a tapered chain, an even branch and a ball inside its parent, blended: every sample of a
// grid through it must match the CPU distance (src/core/skeleton.cpp), whichever links the shader skips.
bool checkSkeletonDistances(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_MESHCHECKS_H
