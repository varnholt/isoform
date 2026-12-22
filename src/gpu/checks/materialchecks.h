#ifndef GPU_CHECKS_MATERIALCHECKS_H
#define GPU_CHECKS_MATERIALCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
// compiles the export as GLSL ES 3.00 (desktop GL 4.3+ accepts it) and renders it once
bool checkShadertoy(const CheckContext& context);
// renders the preview ball of one material and checks the ball shows: the centre differs from the background beside it
bool checkMaterialPreview(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_MATERIALCHECKS_H
