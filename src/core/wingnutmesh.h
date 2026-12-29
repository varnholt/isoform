#ifndef WINGNUTMESH_H
#define WINGNUTMESH_H

#include "core/metricsizes.h"
#include "core/partbuilder.h"

/// \brief continues a part from its last ring in z = 0 up the outside of a wing nut's hub, with both wings, to the ring
/// at the hub's upper edge. The shape matches library/primitives/wing_nut.glsl.
void addWingedHub(PartBuilder& builder, const MetricSize& size);

#endif  // WINGNUTMESH_H
