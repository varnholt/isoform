#include "asset/assetexport.h"

#include <algorithm>
#include <cctype>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>

#include "asset/assetwriter.h"
#include "asset/mapbake.h"
#include "asset/uvunwrap.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "gpu/surfacesampler.h"

namespace
{
/// the sampled surface and the profile parts of a retopology as one triangle mesh
Mesh joinedTriangles(const RetopologyResult& retopology)
{
   Mesh joined;
   auto append = [&joined](const Mesh& mesh)
   {
      const auto offset = static_cast<uint32_t>(joined.positions.size());
      joined.positions.insert(joined.positions.end(), mesh.positions.begin(), mesh.positions.end());
      for (const auto index : mesh.indices)
      {
         joined.indices.push_back(index + offset);
      }
   };
   if (retopology.sampledFaces && retopology.mesh)
   {
      auto sampled = *retopology.mesh;
      sampled.positions.resize(retopology.sampledVertices);
      sampled.faces.resize(retopology.sampledFaces);
      append(sampled.triangulate());
   }
   for (const auto& part : retopology.profiles)
   {
      append(part.second.triangulate());
   }
   return joined;
}
}  // namespace

std::expected<AssetExportSummary, std::string> exportTexturedAsset(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   int texture_size,
   const std::filesystem::path& out
)
{
   if (!(texture_size >= 64 && texture_size <= 16384))
   {
      return std::unexpected("the texture size must be between 64 and 16384");
   }
   auto extension = out.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   if ((extension != ".glb") && (extension != ".obj"))
   {
      return std::unexpected("choose a .glb or .obj file name");
   }
   const Mesh joined = joinedTriangles(retopology);
   if (joined.indices.empty())
   {
      return std::unexpected("the retopology has no faces");
   }
   std::string error;
   const auto unwrapped = unwrapUvs(joined, UvUnwrapOptions{.resolution = texture_size}, error);
   if (!unwrapped)
   {
      return std::unexpected(error);
   }

   // bake the maps from the part's own field; occlusion looks out a few percent of the part's size
   glm::vec3 low(std::numeric_limits<float>::max());
   glm::vec3 high(std::numeric_limits<float>::lowest());
   for (const auto& position : unwrapped->positions)
   {
      low = glm::min(low, position);
      high = glm::max(high, position);
   }
   const auto occlusion_distance = std::max(0.04f * glm::length(high - low), 0.1f);
   const auto code = generateObjectCode(scene, library, part_id);
   SurfaceSampler surface_sampler;
   BakedMaps maps;
   if (!bakeMaps(surface_sampler, code, *unwrapped, texture_size, occlusion_distance, maps, error))
   {
      return std::unexpected(error);
   }

   const auto* part = scene.find(part_id);
   const auto name = part ? part->name : std::string("part");
   const auto written = (extension == ".glb") ? (writeGlb(out, *unwrapped, maps, name, error) && writeCurvaturePng(out, maps, error))
                                              : writeObjWithMaps(out, *unwrapped, maps, name, error);
   if (!written)
   {
      return std::unexpected(error);
   }
   return AssetExportSummary{
      .triangles = unwrapped->indices.size() / 3,
      .vertices = unwrapped->positions.size(),
      .source_vertices = joined.positions.size(),
      .chart_count = unwrapped->chart_count,
      .baked_texels = maps.texels,
   };
}
