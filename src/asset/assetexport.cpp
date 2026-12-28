#include "asset/assetexport.h"

#include <algorithm>
#include <cctype>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "asset/assetwriter.h"
#include "asset/mapbake.h"
#include "asset/uvunwrap.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "core/surfacemap.h"
#include "core/uniquenames.h"
#include "gpu/image.h"
#include "gpu/surfacesampler.h"

namespace
{
/// how far the ambient occlusion looks out: a few percent of the part's size
float occlusionDistance(const glm::vec3& low, const glm::vec3& high)
{
   return std::max(0.04f * glm::length(high - low), 0.1f);
}

/// a retopology's objects as one triangle mesh, so they share a texture, and what is needed to take it apart again
struct JoinedRetopology
{
   Mesh mesh;
   std::vector<JoinedObject> objects;
};

JoinedRetopology joinObjects(const RetopologyResult& retopology, const Scene& scene, int part_id)
{
   JoinedRetopology joined;
   UniqueNames names;
   for (const auto& [id, polygons] : retopology.parts(part_id))
   {
      const auto triangles = polygons.triangulate();
      const auto offset = static_cast<uint32_t>(joined.mesh.positions.size());
      joined.mesh.positions.insert(joined.mesh.positions.end(), triangles.positions.begin(), triangles.positions.end());
      for (const auto index : triangles.indices)
      {
         joined.mesh.indices.push_back(index + offset);
      }
      const auto* object = scene.find(id);
      joined.objects.push_back({names.take(object ? object->name : ""), static_cast<uint32_t>(triangles.positions.size())});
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
/// \brief what the part's look leaves out of the baked colour: the shader generator's errors (e.g. an image layer
/// past the image limit) and pictures that do not decode, which bake as transparent
std::vector<std::string> bakeWarnings(const GeneratedScene& code)
{
   auto warnings = code.errors;
   const auto unreadable = std::ranges::count_if(code.images, [](const auto& bytes) { return decodePixels(*bytes).rgba.empty(); });
   if (unreadable > 0)
   {
      warnings.push_back(std::to_string(unreadable) + " decal or image picture(s) could not be read and are left out of the colour map");
   }
   return warnings;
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
   const Mesh joined = joinObjects(retopology, scene, part_id).mesh;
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
   const auto [joined, joined_objects] = joinObjects(retopology, scene, part_id);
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
   const auto warnings = bakeWarnings(code);
   SurfaceSampler surface_sampler;
   BakedMaps maps;
   if (!bakeMaps(surface_sampler, code, *unwrapped, texture_size, occlusion_distance, maps, error))
   {
      return std::unexpected(error);
   }

   const auto* part = scene.find(part_id);
   const auto name = part ? part->name : std::string("part");
   const auto objects = splitObjects(*unwrapped, joined_objects);
   const auto written = (extension == ".glb") ? (writeGlb(out, objects, maps, name, error) && writeCurvaturePng(out, maps, error))
                                              : writeObjWithMaps(out, objects, maps, error);
   if (!written)
   {
      return std::unexpected(error);
   }
   std::vector<std::string> object_names;
   for (const auto& object : objects)
   {
      object_names.push_back(object.name);
   }
   return AssetExportSummary{
      .objects = std::move(object_names),
      .triangles = unwrapped->indices.size() / 3,
      .vertices = unwrapped->positions.size(),
      .source_vertices = joined.positions.size(),
      .chart_count = unwrapped->chart_count,
      .baked_texels = maps.texels,
      .warnings = warnings,
   };
}
