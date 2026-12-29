#ifndef GPU_CHECKS_MATERIALCHECKS_H
#define GPU_CHECKS_MATERIALCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
// compiles the export as GLSL ES 3.00 (desktop GL 4.3+ accepts it) and renders it once
bool checkShadertoy(const CheckContext& context);
// renders the preview ball of one material and checks the ball shows: the centre differs from the background beside it
bool checkMaterialPreview(const CheckContext& context);
// draws the Library picture of every ready-made part and checks that the part fills it without touching its edge
bool checkPartPictures(const CheckContext& context);
// samples a sphere's surface coordinates with and without a Surface Map part fix: the rows start at the other end, go
// round the other way and the seam turns as the fix says
bool checkSurfacePartFixes(const CheckContext& context);
// samples the colour of a sphere with a red decal as the asset export bakes it: the sticker shows red, nothing is black
bool checkDecalBake(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_MATERIALCHECKS_H
