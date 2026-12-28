#ifndef ASSETEXPORT_H
#define ASSETEXPORT_H

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "asset/autounwrap.h"
#include "gpu/retopologyrun.h"

class NodeLibrary;
class Scene;

/// \brief what a textured asset export produced.
struct AssetExportSummary
{
   std::vector<std::string> objects;  //!< the names of the meshes in the file, one per object
   std::size_t triangles = 0;
   std::size_t vertices = 0;         //!< after splitting at UV seams
   std::size_t source_vertices = 0;  //!< before splitting
   unsigned chart_count = 0;
   std::size_t baked_texels = 0;
   std::vector<std::string> warnings;  //!< what the baked maps leave out, e.g. a decal picture that could not be read
};

/// \brief Auto Unwrap of a part's retopology (see autoUnwrap): samples where the mesh lies in its shapes' surface
/// coordinates on the GPU, then cuts, relaxes and packs the charts for \p options. Pass the result to
/// exportTexturedAsset to bake into that layout. Needs a current OpenGL context with loaded functions.
std::expected<AutoUnwrapResult, std::string> autoUnwrapPart(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   const AutoUnwrapOptions& options
);

/// \brief turns a part's retopology into a game asset: unwraps its objects (the sampled surface, the profile parts and
/// the separate pieces) into one shared texture, bakes colour, normal, occlusion / roughness / metallic and curvature
/// maps from the part's own field and writes \p out with a mesh per object, named like the scene's objects. The
/// extension picks the format: .glb (one file, textures inside) or .obj (OBJ, MTL and PNG maps next to it). The
/// curvature map is written as <stem>_curvature.png next to either. \p layout, from autoUnwrapPart on the same
/// retopology, replaces the general unwrap. Needs a current OpenGL context with loaded functions.
std::expected<AssetExportSummary, std::string> exportTexturedAsset(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   int texture_size,
   const std::filesystem::path& out,
   const UvMesh* layout = nullptr
);

#endif  // ASSETEXPORT_H
