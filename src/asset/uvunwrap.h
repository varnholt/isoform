#ifndef UVUNWRAP_H
#define UVUNWRAP_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/mesh.h"

/// \brief a triangle mesh with one texture coordinate per vertex; vertices on chart seams are split,
/// so a position can appear several times with different coordinates.
struct UvMesh
{
   std::vector<glm::vec3> positions;
   std::vector<glm::vec2> uvs;          //!< in [0, 1], one per position
   std::vector<uint32_t> indices;       //!< three per triangle, counter-clockwise like the input
   std::vector<uint32_t> source_index;  //!< the input vertex each vertex was copied from
   std::vector<uint32_t> chart;         //!< the chart of each triangle
   uint32_t chart_count = 0;
};

/// \brief one object of a mesh that holds several: its name and the run of triangles that belong to it.
struct MeshObject
{
   std::string name;
   std::size_t first_triangle = 0;
   std::size_t triangles = 0;
};

/// \brief the triangles of one object with its own vertices: `vertices` lists the mesh vertices it uses, in order of
/// first use, and `indices` points into that list.
struct MeshObjectSlice
{
   std::vector<uint32_t> vertices;
   std::vector<uint32_t> indices;
};

/// \brief cuts one object out of \p mesh.
MeshObjectSlice sliceObject(const UvMesh& mesh, const MeshObject& object);

/// \brief settings of the unwrap.
struct UvUnwrapOptions
{
   int resolution = 1024;  //!< the texture size in pixels the charts are packed for
   int padding = 4;        //!< pixels kept free around each chart, so baked colours can bleed over the seams
};

/// \brief cuts the mesh into charts that lie flat without much stretching and packs them without
/// overlap into the unit square; returns nothing for an empty mesh, or the error in \p error.
std::optional<UvMesh> unwrapUvs(const Mesh& mesh, const UvUnwrapOptions& options, std::string& error);

#endif  // UVUNWRAP_H
