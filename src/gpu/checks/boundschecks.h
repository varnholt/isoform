#ifndef GPU_CHECKS_BOUNDSCHECKS_H
#define GPU_CHECKS_BOUNDSCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
bool checkUnionBounds(const CheckContext& context);
bool checkCutterBounds(const CheckContext& context);
// moving one object leaves the boxes of the others usable at once, while the moved one's box is never used (#166)
bool checkBoundsAfterMove(const CheckContext& context);
bool checkBoundsAfterPose(const CheckContext& context);
// a ring reaching out of the first search cube, with nothing near its centre, is still found
bool checkBoundsAroundGap(const CheckContext& context);
bool checkBoundsOfFarBend(const CheckContext& context);
bool checkMeasuringProgress(const CheckContext& context);
// skipping far objects must not change the surface: same signs everywhere, same distances and ids near the surface
bool checkCulling(const CheckContext& context);
// a pattern from the Library makes a plate, alone or in a group, thicker on top but not wider
bool checkReliefSides(const CheckContext& context);
bool checkFieldDistances(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_BOUNDSCHECKS_H
