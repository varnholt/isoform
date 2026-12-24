#ifndef ASSETEXPORT_H
#define ASSETEXPORT_H

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>

#include "gpu/retopologyrun.h"

class NodeLibrary;
class Scene;

/// \brief what a textured asset export produced.
struct AssetExportSummary
{
   std::size_t triangles = 0;
   std::size_t vertices = 0;         //!< after splitting at UV seams
   std::size_t source_vertices = 0;  //!< before splitting
   unsigned chart_count = 0;
   std::size_t baked_texels = 0;
};

/// \brief turns a part's retopology into a game asset: joins the sampled surface and the profile parts into one
/// mesh, unwraps it, bakes colour, normal, occlusion / roughness / metallic and curvature maps from the part's own
/// field and writes \p out. The extension picks the format: .glb (one file, textures inside) or .obj (OBJ, MTL and
/// PNG maps next to it). The curvature map is written as <stem>_curvature.png next to either. Needs a current
/// OpenGL context with loaded functions.
std::expected<AssetExportSummary, std::string> exportTexturedAsset(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   int texture_size,
   const std::filesystem::path& out
);

#endif  // ASSETEXPORT_H
