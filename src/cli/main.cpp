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
//   isoform_cli repeat-along <scene> --part <id> --out <scene> --stroke x,y,z;... [--spacing <mm>] [--scale <s>] ...
//   isoform_cli retopology <scene> --part <id> --out <file.obj> [--method quads] [--resolution 0.5] [--budget 8000] ...
//   isoform_cli export-asset <scene> --part <id> --out <file.glb|file.obj> [retopology options] [--texture-size 1024]
//   isoform_cli nodes [--json]
//   isoform_cli plugins [--plugins <folder>] [--json]
//   isoform_cli validate <scene> [--json]
//   isoform_cli key <scene> --out <scene> [--part <id> --target <value> --key <time>:<value> ...] [animation options]
//   isoform_cli shadertoy <scene> --out <file.glsl> [camera options]
// Scenes are the editor's files (JSON). Rendering uses the viewport's renderer and generated code on a hidden window.

#include "cli/arguments.h"
#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/curvetubecommand.h"
#include "cli/nodelisting.h"
#include "cli/plugincommands.h"
#include "cli/repeatcommand.h"
#include "cli/shadowboxcommand.h"
#include "core/nodelibrary.h"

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

int runValidate(const Arguments& arguments, const NodeLibrary& library)
{
   const auto loaded = loadAndCheck(arguments.scene, library);
   if (arguments.json_output)
   {
      std::cout << json{{"ok", loaded.problems.empty()}, {"problems", loaded.problems}}.dump(1) << "\n";
   }
   else
   {
      printProblems(loaded.problems);
      std::printf("%s\n", loaded.problems.empty() ? "ok" : "the scene has problems");
   }
   return loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
}
}  // namespace

int main(int argc, char** argv)
{
   const auto arguments = parseArguments(argc, argv);
   const auto needs_scene =
      arguments && ((arguments->command == "render") || (arguments->command == "export") || (arguments->command == "validate") ||
                    (arguments->command == "sculpt") || (arguments->command == "auto-skeleton") || (arguments->command == "key") ||
                    (arguments->command == "surface-map") || (arguments->command == "decal") || (arguments->command == "shadertoy") ||
                    (arguments->command == "retopology") || (arguments->command == "export-asset") ||
                    (arguments->command == "print-check") || (arguments->command == "repeat-along"));
   if (!arguments || (needs_scene && arguments->scene.empty()))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }

   NodeLibrary library;
   for (const auto& message : library.loadEmbedded())
   {
      std::fprintf(stderr, "library: %s\n", message.c_str());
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
