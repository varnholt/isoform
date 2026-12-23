#ifndef GPU_CHECKS_WORKERCHECKS_H
#define GPU_CHECKS_WORKERCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
bool checkBoundsWorker(const CheckContext& context);
bool checkCancelledWorker(const CheckContext& context);
bool checkWorker(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_WORKERCHECKS_H
