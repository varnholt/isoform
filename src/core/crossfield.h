#pragma once
#include <cstdint>
#include <glm/vec3.hpp>
#include <utility>
#include <vector>

/// \brief a smooth cross field and quad lattice on the vertices of a surface, after Jakob et al., "Instant
/// Field-Aligned Meshes" (2015). Each vertex stores one of four equivalent tangent directions (the other
/// three follow by quarter turns about the normal) and the origin of a square lattice in its tangent plane
/// with spacing `scale`. Smoothing makes neighbouring directions and lattices agree, so lattice points
/// mark where the vertices of a quad mesh along the field belong.
struct CrossField
{
   std::vector<glm::vec3> positions;
   std::vector<glm::vec3> normals;
   std::vector<std::vector<uint32_t>> neighbours;
   std::vector<bool> active;  //!< inactive vertices take no part in smoothing

   std::vector<glm::vec3> directions;  //!< zero until set by a constraint or smoothing
   std::vector<glm::vec3> origins;     //!< lattice origin, in the tangent plane
   std::vector<float> scale;           //!< lattice spacing in millimetres

   /// \brief true where the direction was set before smoothing; it stays, and the vertex's lattice keeps a
   /// line through the vertex along it, so feature lines and row rims become lattice lines.
   std::vector<bool> constrained;

   /// \brief smooths the free directions, then the lattice origins, on a hierarchy of merged vertices from
   /// coarse to fine so that the whole surface agrees quickly. Constrained vertices keep their direction
   /// and a lattice line through them along it.
   void smooth(int iterations);

   /// \brief returns the lattice point closest to vertex `i`.
   glm::vec3 latticePoint(uint32_t i) const;

   /// \brief returns how many lattice steps along vertex `i`'s two axes separate the lattice points of
   /// vertices `i` and `j`: (0, 0) means both belong to the same quad corner, (1, 0) and (0, 1) to the two
   /// ends of a quad edge, (1, 1) to a quad diagonal.
   std::pair<int, int> latticeStep(uint32_t i, uint32_t j) const;
};
