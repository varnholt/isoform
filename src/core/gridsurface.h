#pragma once
#include <glm/vec3.hpp>
#include <optional>
#include "core/marchingtetrahedra.h"

struct GridSample
{
   float value = 0;
   glm::vec3 gradient{0.f};
};

/// \brief trilinear distance and its analytic gradient in world units; nothing outside the grid.
std::optional<GridSample> sampleGrid(const DistanceGrid& grid, glm::vec3 p);

/// \brief moves a point onto the zero surface along the gradient. Fails if it would travel more than
/// a third of a cell or the field is too flat.
std::optional<glm::vec3> projectToSurface(const DistanceGrid& grid, glm::vec3 start);
