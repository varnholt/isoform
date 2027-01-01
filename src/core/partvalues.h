#ifndef PARTVALUES_H
#define PARTVALUES_H

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <vector>

#include "core/metricsizes.h"

/// \brief the numbers of a library part's parameters in the order of its node file.
using PartValues = std::vector<float>;

inline float wholeNumber(float value)
{
   return std::floor(value + 0.5f);
}

/// \brief radius of the hole a screw of this size passes through (ISO 273, medium).
inline float clearanceRadius(float choice)
{
   return 0.5f * metricSize(choice).hole_medium;
}

/// \brief metricOwn() of shaders/fasteners.glsl: a size the user may set, where 0 takes the standard one. The limits keep
/// the part whole.
inline float ownSize(float own, float standard, float least, float most)
{
   return std::clamp((own > 0.f) ? own : standard, least, std::max(least, most));
}

/// \brief rounds the wanted vertices per ring to a multiple of `step`.
inline int roundedTo(int wanted, int step)
{
   return step * std::max(1, (wanted + step / 2) / step);
}

inline glm::vec2 onCircle(float angle)
{
   return {std::cos(angle), std::sin(angle)};
}

#endif  // PARTVALUES_H
