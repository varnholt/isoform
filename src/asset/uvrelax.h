#ifndef UVRELAX_H
#define UVRELAX_H

#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <vector>

/// \brief relaxes one chart's texture coordinates towards a copy of its surface without stretch, as rigid as possible
/// (Liu et al. 2008, "A Local/Global Approach to Mesh Parameterization"): each triangle finds the turn that fits its
/// flat shape best, then all coordinates are solved together. The edge of the chart is free, so seams open as far as
/// the surface needs. Triangles the relaxation leaves turned over (where the start was folded) are untangled by moving
/// their corners. uvs give the start (millimetres) and get the result; positions are the chart's corners in 3D,
/// triangles three indices each into both.
void relaxAsRigidAsPossible(
   const std::vector<glm::vec3>& positions,
   const std::vector<std::uint32_t>& triangles,
   std::vector<glm::vec2>& uvs,
   int iterations
);

#endif  // UVRELAX_H
