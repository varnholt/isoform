#ifndef GPU_CHECKS_VIEWPORTCHECKS_H
#define GPU_CHECKS_VIEWPORTCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
bool checkViewport(const CheckContext& context);
bool checkShadingFailures(const CheckContext& context);
bool checkGlassGrid(const CheckContext& context);
// compiles every primitive and profile of the library on its own, so a broken node file shows up here
bool checkLibraryCompiles(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_VIEWPORTCHECKS_H
