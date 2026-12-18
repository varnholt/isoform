#ifndef MESH_H
#define MESH_H

#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

/// \brief an indexed triangle mesh in millimetres; triangles wind counter-clockwise seen from outside.
struct Mesh
{
   std::vector<glm::vec3> positions;
   std::vector<uint32_t> indices;  //!< three per triangle

   /// \brief returns the number of triangles.
   std::size_t triangleCount() const;

   /// \brief returns the enclosed volume in cubic millimetres (meaningful for closed meshes).
   double volume() const;

   /// \brief returns true when every edge is shared by exactly two triangles with opposite direction,
   /// which slicers need for a printable model.
   bool isWatertight() const;
};

#endif  // MESH_H
