#include "asset/assetexport.h"

#include <algorithm>
#include <cctype>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <map>
#include <set>
#include <string>

#include "asset/assetwriter.h"
#include "asset/mapbake.h"
#include "asset/uvunwrap.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "core/surfacemap.h"
#include "gpu/surfacesampler.h"

namespace
{
/// how far the ambient occlusion looks out: a few percent of the part's size
float occlusionDistance(const glm::vec3& low, const glm::vec3& high)
{
   return std::max(0.04f * glm::length(high - low), 0.1f);
}

/// a retopology as one triangle mesh, and which run of its triangles belongs to which object
struct JoinedTriangles
{
   Mesh mesh;
   std::vector<MeshObject> objects;
};

/// joins the retopology's parts in the order of RetopologyResult::parts. With one mesh per object, each object is
/// named like its scene object (a repeated name gets the object's number); a merged skin is one object named like the
/// part.
JoinedTriangles joinedTriangles(const Scene& scene, int part_id, const RetopologyResult& retopology)
{
   JoinedTriangles joined;
   const bool per_object = !retopology.pieces.empty();
   std::set<std::string> used;
   for (const auto& [id, polygons] : retopology.parts(part_id))
   {
      const auto mesh = polygons.triangulate();
      const auto offset = static_cast<uint32_t>(joined.mesh.positions.size());
      joined.mesh.positions.insert(joined.mesh.positions.end(), mesh.positions.begin(), mesh.positions.end());
      for (const auto index : mesh.indices)
      {
         joined.mesh.indices.push_back(index + offset);
      }
      const auto triangles = mesh.indices.size() / 3;
      if (!per_object && !joined.objects.empty())
      {
         joined.objects.back().triangles += triangles;
         continue;
      }
      const auto* object = scene.find(per_object ? id : part_id);
      auto name = object ? object->name : std::string("part");
      std::ranges::replace_if(name, [](char c) { return (c == '\r') || (c == '\n'); }, ' ');
      if (!used.insert(name).second)
      {
         name += "_" + std::to_string(id);
         used.insert(name);
      }
      joined.objects.push_back({name, joined.mesh.indices.size() / 3 - triangles, triangles});
   }
   return joined;
}

/// the objects in the part's subtree whose Surface Map the artist set to place the seams
std::set<int> objectsWithSeamsPlacedByHand(const SceneObject& part, const NodeLibrary& library)
{
   std::set<int> placed;
   for (const auto& modifier : part.modifiers)
   {
      const NodeType* type = library.find(modifier.type_id);
      if (modifier.enabled && (type != nullptr) && surfacemap::isSurfaceMap(*type) && surfacemap::placesSeamsByHand(*type, modifier))
      {
         placed.insert(part.id);
      }
   }
   for (const auto& child : part.children)
   {
      placed.merge(objectsWithSeamsPlacedByHand(child, library));
   }
   return placed;
}

void nameObjects(const SceneObject& object, std::map<int, std::string>& names)
{
   names[object.id] = object.name;
   for (const auto& child : object.children)
   {
      nameObjects(child, names);
   }
}
}  // namespace

std::expected<AutoUnwrapResult, std::string> autoUnwrapPart(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   const AutoUnwrapOptions& options
)
{
   const auto* part = scene.find(part_id);
   const Mesh joined = joinedTriangles(scene, part_id, retopology).mesh;
   if ((part == nullptr) || joined.indices.empty())
   {
      return std::unexpected("the retopology has no faces");
   }
   const auto points = autoUnwrapSamplePoints(joined);
   std::vector<glm::vec3> normals(points.size(), glm::vec3(0.0f, 0.0f, 1.0f));
   const std::size_t triangles = joined.indices.size() / 3;
   for (std::size_t t = 0; t < triangles; ++t)
   {
      const auto& a = joined.positions[joined.indices[3 * t]];
      const auto n = glm::cross(joined.positions[joined.indices[3 * t + 1]] - a, joined.positions[joined.indices[3 * t + 2]] - a);
      const auto unit = (glm::length(n) > 0.0f) ? glm::normalize(n) : glm::vec3(0.0f, 0.0f, 1.0f);
      normals[t] = unit;
      normals[triangles + 3 * t] = normals[triangles + 3 * t + 1] = normals[triangles + 3 * t + 2] = unit;
   }
   glm::vec3 low(std::numeric_limits<float>::max());
   glm::vec3 high(std::numeric_limits<float>::lowest());
   for (const auto& position : joined.positions)
   {
      low = glm::min(low, position);
      high = glm::max(high, position);
   }
   SurfaceSampler sampler;
   std::vector<SurfaceCoordinateSample> samples;
   std::string error;
   if (!sampler.sampleCoordinates(
          generateObjectSurfaceCheckCode(scene, library, part_id), points, normals, occlusionDistance(low, high), samples, error
       ))
   {
      return std::unexpected(error);
   }
   AutoUnwrapSurface surface;
   surface.centres.assign(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(triangles));
   surface.corners.assign(samples.begin() + static_cast<std::ptrdiff_t>(triangles), samples.end());
   nameObjects(*part, surface.object_names);
   surface.hand_placed_seams = objectsWithSeamsPlacedByHand(*part, library);
   return autoUnwrap(joined, surface, options);
}

std::expected<AssetExportSummary, std::string> exportTexturedAsset(
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   const RetopologyResult& retopology,
   int texture_size,
   const std::filesystem::path& out,
   const UvMesh* layout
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
   const auto parts = joinedTriangles(scene, part_id, retopology);
   const Mesh& joined = parts.mesh;
   if (joined.indices.empty())
   {
      return std::unexpected("the retopology has no faces");
   }
   std::string error;
   if ((layout != nullptr) && (layout->indices.size() != joined.indices.size()))
   {
      return std::unexpected("the Auto Unwrap layout belongs to another mesh; unwrap again");
   }
   const auto unwrapped =
      (layout != nullptr) ? std::optional<UvMesh>(*layout) : unwrapUvs(joined, UvUnwrapOptions{.resolution = texture_size}, error);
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
   const auto occlusion_distance = occlusionDistance(low, high);
   const auto code = generateObjectCode(scene, library, part_id);
   SurfaceSampler surface_sampler;
   BakedMaps maps;
   if (!bakeMaps(surface_sampler, code, *unwrapped, texture_size, occlusion_distance, maps, error))
   {
      return std::unexpected(error);
   }

   const auto* part = scene.find(part_id);
   const auto name = part ? part->name : std::string("part");
   const auto written = (extension == ".glb")
                           ? (writeGlb(out, *unwrapped, parts.objects, maps, name, error) && writeCurvaturePng(out, maps, error))
                           : writeObjWithMaps(out, *unwrapped, parts.objects, maps, error);
   if (!written)
   {
      return std::unexpected(error);
   }
   return AssetExportSummary{
      .objects = parts.objects,
      .triangles = unwrapped->indices.size() / 3,
      .vertices = unwrapped->positions.size(),
      .source_vertices = joined.positions.size(),
      .chart_count = unwrapped->chart_count,
      .baked_texels = maps.texels,
   };
}
