#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/offscreencontext.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/surfacemap.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"
#include "gpu/surfacesampler.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <glm/geometric.hpp>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace
{
constexpr float probe_occlusion_mm = 1.0f;  // the sampler's occlusion reach; not read here
constexpr float full_turn_degrees = 360.0f;

const NodeInstance* findSurfaceMap(const SceneObject& part, const NodeType& type)
{
   for (const auto& modifier : part.modifiers)
   {
      if (modifier.type_id == type.id)
      {
         return &modifier;
      }
   }
   return nullptr;
}

void setPartFix(const SurfaceMapRequest& request, NodeInstance& map)
{
   if (request.clear_fixes)
   {
      map.part_fixes.clear();
   }
   if (!request.fix_part)
   {
      return;
   }
   SurfacePartFix& fix = surfacemap::partFix(map, *request.fix_part);
   fix.from_other_end = request.from_other_end.value_or(fix.from_other_end);
   fix.reversed = request.reversed.value_or(fix.reversed);
   fix.seam_turn_degrees = request.seam_turn_degrees.value_or(fix.seam_turn_degrees);
}

json probedToJson(const std::vector<SurfaceCoordinateSample>& probed)
{
   json points = json::array();
   for (const auto& sample : probed)
   {
      points.push_back(
         {{"part", sample.part},
          {"along", sample.along},
          {"part_length", sample.part_length},
          {"around", sample.around},
          {"ring", sample.ring}}
      );
   }
   return points;
}

void printMap(
   bool as_json,
   const SceneObject& part,
   const NodeType& type,
   const NodeInstance& map,
   bool added,
   const std::vector<SurfaceCoordinateSample>& probed
)
{
   const auto value = [&](const char* name) { return map.values[static_cast<std::size_t>(type.parameterIndex(name))]; };
   const glm::vec3 position = value("gizmo_position");
   const glm::vec3 rotation = value("gizmo_rotation");
   const glm::vec3 size = value("gizmo_size");
   if (as_json)
   {
      json result{
         {"ok", true},
         {"part", part.id},
         {"added", added},
         {"mode", surfacemap::modeName(surfacemap::modeOf(type, map))},
         {"gizmo_position", {position.x, position.y, position.z}},
         {"gizmo_rotation", {rotation.x, rotation.y, rotation.z}},
         {"gizmo_size", {size.x, size.y, size.z}},
         {"bend", value("bend").x},
         {"part_fixes", partFixesToJson(map.part_fixes)},
      };
      if (!probed.empty())
      {
         result["points"] = probedToJson(probed);
      }
      std::cout << result.dump(1) << "\n";
      return;
   }
   std::printf(
      "%s on part %d: %s, gizmo at %.1f, %.1f, %.1f mm, %.1f x %.1f x %.1f mm\n",
      added ? "added Surface Map" : "Surface Map",
      part.id,
      surfacemap::modeName(surfacemap::modeOf(type, map)),
      position.x,
      position.y,
      position.z,
      size.x,
      size.y,
      size.z
   );
   for (const auto& fix : map.part_fixes)
   {
      std::printf(
         "  part %d: rows start at its %s end, go round %s, seam turned %.1f degrees\n",
         fix.part,
         fix.from_other_end ? "other" : "own",
         fix.reversed ? "the other way" : "as the shape says",
         fix.seam_turn_degrees
      );
   }
   for (const auto& sample : probed)
   {
      std::printf(
         "  point on surface part %d: %.1f of %.1f mm along, %.3f round, row %.1f mm\n",
         sample.part,
         sample.along,
         sample.part_length,
         sample.around,
         sample.ring
      );
   }
}

// the part's Surface Map, added on top of its stack when it has none; fitted is set when it is new
NodeInstance* surfaceMapOf(SceneObject& part, const NodeType& type, bool& added)
{
   for (auto& modifier : part.modifiers)
   {
      if (modifier.type_id == type.id)
      {
         added = false;
         return &modifier;
      }
   }
   part.modifiers.push_back(NodeInstance::fromType(type));
   added = true;
   return &part.modifiers.back();
}

void setValue(const NodeType& type, NodeInstance& map, const char* name, const glm::vec3& value)
{
   const int index = type.parameterIndex(name);
   if (index >= 0)
   {
      map.values[static_cast<std::size_t>(index)] = clampToSpec(type.parameters[static_cast<std::size_t>(index)], value);
   }
}

// fits the gizmo around the part's measured box; false when it cannot be measured
bool fitToPart(
   const Scene& scene,
   const NodeLibrary& library,
   const NodeType& type,
   SceneObject& part,
   NodeInstance& map,
   std::string& error
)
{
   SceneBounds bounds;
   bounds.measureAll(scene, library);
   const auto box = bounds.boundsOf(part.id);
   if (!box)
   {
      error = "the part could not be measured, so its gizmo stays where it is";
      return false;
   }
   surfacemap::fitGizmo(type, map, surfacemap::boxInObjectSpace(*box, scene.worldMatrix(part.id)));
   return true;
}
// where the points lie in the part's surface coordinates, fixes included; points off the surface move onto it
std::expected<std::vector<SurfaceCoordinateSample>, std::string>
probeSurface(const Scene& scene, const NodeLibrary& library, int part_id, const std::vector<glm::vec3>& points)
{
   const GeneratedScene code = generateObjectSurfaceCheckCode(scene, library, part_id);
   if (!code.errors.empty())
   {
      return std::unexpected(code.errors.front());
   }
   // a first guess at the surface's direction: away from the part's centre; the sampler measures the real one
   const glm::vec3 centre = glm::vec3(scene.worldMatrix(part_id)[3]);
   std::vector<glm::vec3> normals;
   for (const auto& point : points)
   {
      const glm::vec3 away = point - centre;
      normals.push_back((glm::length(away) > 0.0f) ? glm::normalize(away) : glm::vec3(0.0f, 0.0f, 1.0f));
   }
   SurfaceSampler sampler;
   std::vector<SurfaceCoordinateSample> samples;
   std::string error;
   if (!sampler.sampleCoordinates(code, points, normals, probe_occlusion_mm, samples, error))
   {
      return std::unexpected(error);
   }
   return samples;
}

// the Fix surface tool's gestures at points: a click starts the rows at the nearest end, a seam drag turns the seam
bool applyGestures(
   const SurfaceMapRequest& request,
   const Scene& scene,
   const NodeLibrary& library,
   int part_id,
   NodeInstance& map,
   std::string& error
)
{
   const auto gesture = [&](const glm::vec3& point, auto&& change)
   {
      const auto probed = probeSurface(scene, library, part_id, {point});
      if (!probed)
      {
         error = probed.error();
         return false;
      }
      const SurfaceCoordinateSample& sample = probed->front();
      if (sample.part < 0)
      {
         error = "the point is on no surface part: the part gives no surface coordinates there";
         return false;
      }
      change(sample, surfacemap::partFix(map, sample.part));
      return true;
   };
   if (request.start_at && !gesture(
                              *request.start_at,
                              [](const SurfaceCoordinateSample& sample, SurfacePartFix& fix)
                              {
                                 if (sample.along > 0.5f * sample.part_length)
                                 {
                                    fix.from_other_end = !fix.from_other_end;
                                 }
                              }
                           ))
   {
      return false;
   }
   return !request.seam_at ||
          gesture(
             *request.seam_at,
             [](const SurfaceCoordinateSample& sample, SurfacePartFix& fix)
             { fix.seam_turn_degrees = std::remainder(fix.seam_turn_degrees - sample.around * full_turn_degrees, full_turn_degrees); }
          );
}
}  // namespace

int runSurfaceMap(const Arguments& arguments, const NodeLibrary& library)
{
   const NodeType* type = library.find(surfacemap::node_id);
   const auto mode = arguments.surface_map.mode.empty() ? std::optional<surfacemap::Mode>(surfacemap::Mode::FromShape)
                                                        : surfacemap::modeFromName(arguments.surface_map.mode);
   // a turn that is not a number would be saved as null, and the scene would no longer open
   const bool turn_ok = std::isfinite(arguments.surface_map.seam_turn_degrees.value_or(0.0f)) &&
                        std::isfinite(arguments.surface_map.bend_degrees.value_or(0.0f));
   if ((arguments.parts.size() != 1) || !mode || (type == nullptr) || !turn_ok)
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   SceneObject* part = loaded.scene.find(arguments.parts.front());
   if ((part == nullptr) || (part->kind != SceneObject::Kind::Shape))
   {
      std::fprintf(stderr, "no shape with id %d\n", arguments.parts.front());
      return exit_problems;
   }
   const auto& request = arguments.surface_map;
   const auto only_list = arguments.out.empty();
   const bool changes_fixes_at_points = request.start_at || request.seam_at;
   if (only_list && changes_fixes_at_points)
   {
      std::fprintf(stderr, "--start-at and --seam-at change the map: give --out\n");
      return exit_usage;
   }
   const NodeInstance* listed = findSurfaceMap(*part, *type);
   if (only_list && (listed == nullptr))
   {
      std::fprintf(stderr, "part %d has no Surface Map\n", part->id);
      return exit_problems;
   }
   std::string error;
   OffscreenContext context;
   const bool needs_gpu = !request.probe.empty() || changes_fixes_at_points || request.fit || (listed == nullptr);
   if (needs_gpu && (!context.create(error) || !loadGlFunctions(error)))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto probe = [&]() -> std::optional<std::vector<SurfaceCoordinateSample>>
   {
      if (request.probe.empty())
      {
         return std::vector<SurfaceCoordinateSample>{};
      }
      auto probed = probeSurface(loaded.scene, library, part->id, request.probe);
      if (!probed)
      {
         std::fprintf(stderr, "%s\n", probed.error().c_str());
         return std::nullopt;
      }
      return std::move(*probed);
   };
   if (only_list)
   {
      const auto probed = probe();
      if (!probed)
      {
         return exit_problems;
      }
      printMap(arguments.json_output, *part, *type, *listed, false, *probed);
      return EXIT_SUCCESS;
   }
   bool added = false;
   NodeInstance& map = *surfaceMapOf(*part, *type, added);
   if (!request.mode.empty() || added)
   {
      setValue(*type, map, "mode", glm::vec3(static_cast<float>(*mode)));
   }
   if (request.tile)
   {
      setValue(*type, map, "tile", glm::vec3(*request.tile, 0.0f));
   }
   if (request.offset)
   {
      setValue(*type, map, "offset", glm::vec3(*request.offset, 0.0f));
   }
   if (request.rotation_degrees)
   {
      setValue(*type, map, "rotation", glm::vec3(*request.rotation_degrees));
   }
   setPartFix(request, map);
   if ((added || request.fit) && !fitToPart(loaded.scene, library, *type, *part, map, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   // given values win over the fitted gizmo
   const std::pair<const char*, const std::optional<glm::vec3>&> gizmo[] = {
      {"gizmo_position", request.gizmo_position},
      {"gizmo_rotation", request.gizmo_rotation},
      {"gizmo_size", request.gizmo_size},
   };
   for (const auto& [name, value] : gizmo)
   {
      if (value)
      {
         setValue(*type, map, name, *value);
      }
   }
   if (request.bend_degrees)
   {
      setValue(*type, map, "bend", glm::vec3(*request.bend_degrees));
   }
   if (changes_fixes_at_points && !applyGestures(request, loaded.scene, library, part->id, map, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto probed = probe();
   if (!probed)
   {
      return exit_problems;
   }
   if (!saveToolScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   printMap(arguments.json_output, *part, *type, map, added, *probed);
   return EXIT_SUCCESS;
}
