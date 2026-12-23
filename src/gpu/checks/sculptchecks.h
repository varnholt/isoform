#ifndef GPU_CHECKS_SCULPTCHECKS_H
#define GPU_CHECKS_SCULPTCHECKS_H

#include "gpu/checks/checkcommon.h"

namespace gpucheck
{
// Convert to sculpt on a placed sphere: the object keeps its id, kind of place and position; its volume holds the
// sphere's surface within a cell; the scene code reads the volume from its 3D texture (the sampled grid matches);
// and meshing (as STL export does) puts every vertex on the sphere within a cell.
bool checkSculptConversion(const CheckContext& context);
}  // namespace gpucheck

#endif  // GPU_CHECKS_SCULPTCHECKS_H
