#pragma once
#include <algorithm>
#include <cstdint>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

// Small measures of triangles and edges shared by the remeshing steps.

/// \brief returns the area against the squared edge lengths: a right isosceles triangle scores 0.25,
/// an equilateral one about 0.144, a sliver approaches zero.
inline float triangleQuality(glm::vec3 a, glm::vec3 b, glm::vec3 c)
{
   const auto u = b - a, v = c - b, w = a - c;
   return glm::length(glm::cross(u, v)) / (glm::dot(u, u) + glm::dot(v, v) + glm::dot(w, w));
}

/// \brief returns true for a sliver as the mesh quality report counts it: the longest edge is more than
/// ten times the height across it.
inline bool isSliver(glm::vec3 a, glm::vec3 b, glm::vec3 c)
{
   constexpr float longest_to_height = 10.f;
   const auto square = [](glm::vec3 d) { return glm::dot(d, d); };
   const float longest = std::max({square(b - a), square(c - b), square(a - c)});
   return longest > longest_to_height * glm::length(glm::cross(b - a, c - a));
}

/// \brief returns a map key for the half-edge from one vertex to another.
inline uint64_t directedEdgeKey(uint32_t from, uint32_t to)
{
   return (uint64_t(from) << 32) | to;
}

/// \brief returns a map key for the edge between two vertices, the same in both directions.
inline uint64_t edgeKey(uint32_t a, uint32_t b)
{
   return directedEdgeKey(std::min(a, b), std::max(a, b));
}
