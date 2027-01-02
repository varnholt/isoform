// isoform_cli: works with scene files without the editor window, e.g. for scripts and agents.
//   isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--checker]
//      [--checker-size <mm>] [--exact]
//      [--matcap <name>] [--matcap-tint] [--gl 41] [--time <s>] [--turntable <frames>] [--yaw <deg>] [--pitch <deg>]
//      [--frame x,y,z,x,y,z] [--json]
//   isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--format stl|<plugin format>] [--plugins <folder>] [--json]
//   isoform_cli print-check <scene> [--min-wall 0.8] [--overhang 45] [--resolution 0.2] [--json]
//   isoform_cli sculpt <scene> --part <id> --out <scene> [--resolution <mm>] [brush options and strokes, see usage_text]
//   isoform_cli shadowbox [<scene>] --out <scene> [--front ...] [--side ...] [--top ...] [--at x,y,z] [--json]
//   isoform_cli auto-skeleton <scene> --part <id> --out <scene> [--resolution <mm>] [--max-balls <n>] [--json]
//   isoform_cli surface-map <scene> --part <id> [--out <scene>] [--mode <mode>] [--tile u,v] [--offset u,v] [--rotation <deg>]
//      [--fit] [--fix-part <n> [--from-other-end on|off] [--reversed on|off] [--seam-turn <deg>]] [--clear-fixes] [--json]
//   isoform_cli curve-tube [<scene>] --out <scene> --stroke x,y,z;... [--radius <mm>] [--end-scale <s>] [--spacing <s>]
//      [--smoothing <n>] [--subtract] [--json]
//   isoform_cli drop <scene> --part <id> [--out <scene>] [--sink <mm>]
//   isoform_cli scatter <scene> --part <id> --on <id> [--out <scene>] [--count <n>] ...
//   isoform_cli repeat-along <scene> --part <id> --out <scene> --stroke x,y,z;... [--spacing <mm>] [--scale <s>] ...
//   isoform_cli retopology <scene> --part <id> --out <file.obj> [--method quads] [--resolution 0.5] [--budget 8000] ...
//   isoform_cli export-asset <scene> --part <id> --out <file.glb|file.obj> [retopology options] [--texture-size 1024]
//   isoform_cli nodes [--json]
//   isoform_cli plugins [--plugins <folder>] [--json]
//   isoform_cli validate <scene|node.glsl> [--json]
//   isoform_cli key <scene> --out <scene> [--part <id> --target <value> --key <time>:<value> ...] [animation options]
//   isoform_cli drive <scene> --part <id> --by <id> [--as mesh|axle] [--angle <deg>] [--offset <mm>] [--flip] [--out <scene>]
//   isoform_cli shadertoy <scene> --out <file.glsl> [camera options]
//   isoform_cli undo <scene> [--steps 1] [--list] [--json]
// Scenes are the editor's files (JSON). Rendering uses the viewport's renderer and generated code on a hidden window.

#include "cli/arguments.h"
#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/curvetubecommand.h"
#include "cli/nodelisting.h"
#include "cli/plugincommands.h"
#include "cli/repeatcommand.h"
#include "cli/shadowboxcommand.h"
#include "core/colortext.h"
#include "core/filepaths.h"
#include "core/nodelibrary.h"
#include "core/scenehistory.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>

namespace
{
int runNodes(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.json_output)
   {
      std::cout << nodeListingJson(library).dump(1) << "\n";
   }
   else
   {
      std::cout << nodeListingText(library);
   }
   return EXIT_SUCCESS;
}

// every material colour and light colour of the scene, linear as stored and as the hex a colour picker shows
void collectColors(const SceneObject& object, const NodeLibrary& library, json& colors)
{
   const auto add = [&](const char* where, int layer, const std::string& parameter, const glm::vec3& value)
   {
      json entry{{"object", object.id}, {"name", object.name}, {"in", where}, {"parameter", parameter}};
      if (layer >= 0)
      {
         entry["layer"] = layer;
      }
      entry["linear"] = {value.r, value.g, value.b};
      entry["hex"] = colortext::hexFromLinear(value);
      colors.push_back(entry);
   };
   if (object.kind == SceneObject::Kind::Light)
   {
      add("light", -1, "color", object.light.color);
   }
   for (std::size_t layer = 0; layer < object.material.size(); ++layer)
   {
      const auto& look = object.material[layer].look;
      if (const auto* type = library.find(look.type_id))
      {
         for (std::size_t i = 0; (i < type->parameters.size()) && (i < look.values.size()); ++i)
         {
            if (type->parameters[i].unit == ParameterUnit::Color)
            {
               add("material", static_cast<int>(layer), type->parameters[i].name, look.values[i]);
            }
         }
      }
   }
   for (const auto& child : object.children)
   {
      collectColors(child, library, colors);
   }
}

int runValidate(const Arguments& arguments, const NodeLibrary& library)
{
   const auto loaded = loadAndCheck(arguments.scene, library);
   if (arguments.json_output)
   {
      auto colors = json::array();
      if (loaded.loaded)
      {
         collectColors(loaded.scene.root(), library, colors);
      }
      std::cout << json{{"ok", loaded.problems.empty()}, {"problems", loaded.problems}, {"colors", colors}}.dump(1) << "\n";
   }
   else
   {
      printProblems(loaded.problems);
      std::printf("%s\n", loaded.problems.empty() ? "ok" : "the scene has problems");
   }
   return loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
}
// puts back an earlier version a command overwrote, or lists them
int runUndo(const Arguments& arguments)
{
   const std::filesystem::path scene = arguments.scene;
   std::string problem;
   int restored = 0;
   if (!arguments.undo_list)
   {
      problem = scenehistory::undo(scene, arguments.undo_steps);
      restored = problem.empty() ? arguments.undo_steps : 0;
   }
   const auto versions = scenehistory::versions(scene);
   if (arguments.json_output)
   {
      auto listed = json::array();
      for (const auto& version : versions)
      {
         listed.push_back({{"steps", version.number}, {"path", version.path.generic_string()}});
      }
      json result{
         {"ok", problem.empty()},
         {"problem", problem},
         {"scene", scene.generic_string()},
         {"restored_steps", restored},
         {"earlier_versions", listed}
      };
      if (restored > 0)
      {
         result["replaced_version_kept_at"] = scenehistory::undonePath(scene).generic_string();
      }
      std::cout << result.dump(1) << "\n";
   }
   else if (!problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
   }
   else
   {
      if (restored > 0)
      {
         std::printf(
            "took back %d change(s); the replaced file is kept as %s\n", restored, scenehistory::undonePath(scene).generic_string().c_str()
         );
      }
      std::printf("%zu earlier version(s) left in %s\n", versions.size(), scenehistory::folder(scene).generic_string().c_str());
   }
   return problem.empty() ? EXIT_SUCCESS : exit_problems;
}
}  // namespace

int runCpuSdfCompare(int argc, char** argv, const NodeLibrary& library);

int main(int argc, char** argv)
{
   if ((argc > 1) && (std::string(argv[1]) == "cpu-sdf-compare"))
   {
      NodeLibrary library;
      library.loadEmbedded();
      return runCpuSdfCompare(argc, argv, library);
   }
   const auto arguments = parseArguments(argc, argv);
   const auto needs_scene =
      arguments &&
      ((arguments->command == "render") || (arguments->command == "export") || (arguments->command == "validate") ||
       (arguments->command == "sculpt") || (arguments->command == "auto-skeleton") || (arguments->command == "key") ||
       (arguments->command == "surface-map") || (arguments->command == "decal") || (arguments->command == "sky") ||
       (arguments->command == "water") || (arguments->command == "shadertoy") || (arguments->command == "retopology") ||
       (arguments->command == "export-asset") || (arguments->command == "print-check") || (arguments->command == "repeat-along") ||
       (arguments->command == "drop") || (arguments->command == "scatter") || (arguments->command == "place-camera") ||
       (arguments->command == "drive") || (arguments->command == "undo") || (arguments->command == "save-part"));
   if (!arguments || (needs_scene && arguments->scene.empty()))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }

   if (arguments->command == "undo")
   {
      return runUndo(*arguments);
   }

   NodeLibrary library;
   for (const auto& message : library.loadEmbedded())
   {
      std::fprintf(stderr, "library: %s\n", message.c_str());
   }

   // the editor's user nodes, so a scene made with them opens here too
   for (const auto& message : library.loadFolder(programFolder() / "nodes"))
   {
      std::fprintf(stderr, "nodes: %s\n", message.c_str());
   }

   if (arguments->command == "revolve-obj" || arguments->command == "profile-obj" || arguments->command == "sdf-obj")
   {
      return runPartsObj(*arguments, library);
   }
   if (arguments->command == "nodes")
   {
      return runNodes(*arguments, library);
   }
   if (arguments->command == "validate")
   {
      if (arguments->scene.ends_with(".glsl"))
      {
         return runValidateNode(*arguments, library);
      }
      return runValidate(*arguments, library);
   }
   if (arguments->command == "render")
   {
      return runRender(*arguments, library);
   }
   if (arguments->command == "print-check")
   {
      return runPrintCheck(*arguments, library);
   }
   if (arguments->command == "plugins")
   {
      return runPluginList(pluginFolderOrDefault(arguments->plugin_folder), arguments->json_output);
   }
   if (arguments->command == "export")
   {
      return runExport(*arguments, library);
   }
   if (arguments->command == "sculpt")
   {
      return runSculpt(*arguments, library);
   }
   UserParts own_parts;
   if ((arguments->command == "parts") || (arguments->command == "add-part") || (arguments->command == "save-part"))
   {
      for (const auto& message : own_parts.load(userparts::defaultFolder(), library))
      {
         std::fprintf(stderr, "%s\n", message.c_str());
      }
   }
   if (arguments->command == "save-part")
   {
      SavePartRequest request = arguments->save_part;
      request.scene = arguments->scene;
      request.objects = arguments->parts;
      request.json_output = arguments->json_output;
      return runSavePart(request, library, own_parts);
   }
   if (arguments->command == "parts")
   {
      PartListRequest request = arguments->part_list;
      request.json_output = arguments->json_output;
      return runPartList(request, library, own_parts);
   }
   if (arguments->command == "add-part")
   {
      AddPartRequest request = arguments->add_part;
      request.scene = arguments->scene;
      request.out = arguments->out;
      request.json_output = arguments->json_output;
      return runAddPart(request, library, own_parts);
   }
   if (arguments->command == "shadowbox")
   {
      ShadowBoxRequest request = arguments->shadowbox;
      request.scene = arguments->scene;
      request.out = arguments->out;
      request.json_output = arguments->json_output;
      return runShadowBox(request, library);
   }
   if (arguments->command == "auto-skeleton")
   {
      return runAutoSkeleton(*arguments, library);
   }
   if (arguments->command == "surface-map")
   {
      return runSurfaceMap(*arguments, library);
   }
   if (arguments->command == "place-camera")
   {
      return runPlaceCamera(*arguments, library);
   }
   if (arguments->command == "drive")
   {
      return runDrive(*arguments, library);
   }
   if (arguments->command == "wear")
   {
      return runWear(*arguments, library);
   }
   if (arguments->command == "sky")
   {
      return runSky(*arguments, library);
   }
   if (arguments->command == "water")
   {
      return runWater(*arguments, library);
   }
   if (arguments->command == "decal")
   {
      return runDecal(*arguments, library);
   }
   if (arguments->command == "curve-tube")
   {
      CurveTubeRequest request = arguments->curve_tube;
      request.scene = arguments->scene;
      request.out = arguments->out;
      request.json_output = arguments->json_output;
      return runCurveTube(request, library);
   }
   if (arguments->command == "repeat-along")
   {
      RepeatRequest request = arguments->repeat;
      request.scene = arguments->scene;
      request.out = arguments->out;
      request.part = arguments->parts.empty() ? 0 : arguments->parts.front();
      request.json_output = arguments->json_output;
      return runRepeatAlong(request, library);
   }
   if ((arguments->command == "drop") || (arguments->command == "scatter"))
   {
      PlaceRequest request = arguments->place;
      request.scene = arguments->scene;
      request.out = arguments->out;
      request.parts = arguments->parts;
      request.json_output = arguments->json_output;
      if (request.parts.empty())
      {
         std::fprintf(stderr, "%s needs at least one --part <id>\n", arguments->command.c_str());
         return exit_usage;
      }
      return (arguments->command == "drop") ? runDrop(request, library) : runScatter(request, library);
   }
   if (arguments->command == "key")
   {
      return runKey(*arguments, library);
   }
   if (arguments->command == "shadertoy")
   {
      return runShadertoy(*arguments, library);
   }
   if ((arguments->command == "retopology") || (arguments->command == "export-asset"))
   {
      return runRetopologyCommand(*arguments, library);
   }
   std::fprintf(stderr, "%s", usage_text);
   return exit_usage;
}
