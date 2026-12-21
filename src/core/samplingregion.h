#ifndef SAMPLINGREGION_H
#define SAMPLINGREGION_H

#include "core/bounds.h"
#include "core/marchingtetrahedra.h"
#include "core/scene.h"

/// \brief returns a generous box around the visible shapes' origins and outline points, as the area in which to
/// search for the real bounds. Lights are left out: they stand far from the model and have no surface.
Bounds surfaceSearchBox(const Scene& scene);

/// \brief lays out a sampling grid over the bounds with empty cells around them, so the mesh closes instead of
/// running into the grid border. The values are left empty.
DistanceGrid gridAround(const Bounds& bounds, float cell_size);

/// \brief the number of samples in a grid.
double sampleCount(const DistanceGrid& grid);

#endif  // SAMPLINGREGION_H
