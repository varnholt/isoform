#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/offscreencontext.h"
#include "core/scenejson.h"
#include "core/surfacemap.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

using json = nlohmann::json;

namespace
{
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

void printMap(bool as_json, const SceneObject& part, const NodeType& type, const NodeInstance& map, bool added)
{
   const auto value = [&](const char* name) { return map.values[static_cast<std::size_t>(type.parameterIndex(name))]; };
   const glm::vec3 position = value("gizmo_position");
   const glm::vec3 size = value("gizmo_size");
   if (as_json)
   {
      std::cout << json{
                      {"ok", true},
                      {"part", part.id},
                      {"added", added},
                      {"mode", surfacemap::modeName(surfacemap::modeOf(type, map))},
                      {"gizmo_position", {position.x, position.y, position.z}},
                      {"gizmo_size", {size.x, size.y, size.z}},
                      {"part_fixes", partFixesToJson(map.part_fixes)},
                   }
                      .dump(1)
                << "\n";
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
   OffscreenContext context;
   if (!context.create(error) || !loadGlFunctions(error))
   {
      return false;
   }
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
}  // namespace

int runSurfaceMap(const Arguments& arguments, const NodeLibrary& library)
{
   const NodeType* type = library.find(surfacemap::node_id);
   const auto mode = arguments.surface_map.mode.empty() ? std::optional<surfacemap::Mode>(surfacemap::Mode::FromShape)
                                                        : surfacemap::modeFromName(arguments.surface_map.mode);
   // a turn that is not a number would be saved as null, and the scene would no longer open
   const bool turn_ok = std::isfinite(arguments.surface_map.seam_turn_degrees.value_or(0.0f));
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
   const NodeInstance* listed = findSurfaceMap(*part, *type);
   if (only_list && (listed == nullptr))
   {
      std::fprintf(stderr, "part %d has no Surface Map\n", part->id);
      return exit_problems;
   }
   if (only_list)
   {
      printMap(arguments.json_output, *part, *type, *listed, false);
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
   std::string error;
   if ((added || request.fit) && !fitToPart(loaded.scene, library, *type, *part, map, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   if (!saveScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   printMap(arguments.json_output, *part, *type, map, added);
   return EXIT_SUCCESS;
}
