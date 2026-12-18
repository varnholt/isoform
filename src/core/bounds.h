#ifndef BOUNDS_H
#define BOUNDS_H

#include <glm/vec3.hpp>
#include <unordered_map>

/// \brief an axis-aligned box in millimetres.
struct Bounds
{
   glm::vec3 min{0.0f};
   glm::vec3 max{0.0f};
};

/// \brief world-space boxes of scene objects by object id; the generator uses them to skip far-away objects.
using ObjectBoundsMap = std::unordered_map<int, Bounds>;

#endif  // BOUNDS_H
