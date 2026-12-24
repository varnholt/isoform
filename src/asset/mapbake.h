#ifndef MAPBAKE_H
#define MAPBAKE_H

#include <cstdint>
#include <string>
#include <vector>

#include "asset/uvunwrap.h"
#include "core/shadergenerator.h"

class SurfaceSampler;

/// \brief an 8-bit RGBA image, rows from the top (v = 1 is row 0, as glTF and OBJ viewers expect).
struct BakedImage
{
   int size = 0;
   std::vector<std::uint8_t> rgba;
};

/// \brief the texture maps of an unwrapped mesh, in the PBR metallic-roughness layout of glTF.
struct BakedMaps
{
   BakedImage color;        //!< material colour mixed with sculpt paint (sRGB)
   BakedImage normal;       //!< tangent-space normal, in the space of UvMesh tangents from vertexTangents()
   BakedImage occlusion;    //!< R: ambient occlusion, G: roughness, B: metallic (glTF reads all three from it)
   BakedImage curvature;    //!< grey: mid grey is flat, lighter convex, darker concave (edge wear, dirt masks)
   std::size_t texels = 0;  //!< texels covered by triangles
};

/// \brief smooth vertex normals; vertices split at UV seams share the normal of their source vertex.
std::vector<glm::vec3> vertexNormals(const UvMesh& mesh);

/// \brief per vertex tangent (xyz) and handedness (w) from the UV layout, as glTF's TANGENT attribute.
std::vector<glm::vec4> vertexTangents(const UvMesh& mesh, const std::vector<glm::vec3>& normals);

/// \brief rasterizes the mesh's triangles in UV space at \p size, samples the scene's surface per texel and fills the
/// charts' padding with the nearest chart colours so mipmaps and filtering do not show seams.
bool bakeMaps(
   SurfaceSampler& sampler,
   const GeneratedScene& scene,
   const UvMesh& mesh,
   int size,
   float occlusion_distance,
   BakedMaps& maps,
   std::string& error
);

/// \brief encodes an image as PNG.
std::vector<std::uint8_t> encodePng(const BakedImage& image);

#endif  // MAPBAKE_H
