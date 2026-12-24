// isoform_cli: works with scene files without the editor window, e.g. for scripts and agents.
//   isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--exact]
//      [--matcap <name>] [--matcap-tint] [--gl 41] [--time <s>] [--turntable <frames>] [--yaw <deg>] [--pitch <deg>]
//      [--frame x,y,z,x,y,z] [--json]
//   isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--format stl|<plugin format>] [--plugins <folder>] [--json]
//   isoform_cli print-check <scene> [--min-wall 0.8] [--overhang 45] [--resolution 0.2] [--json]
//   isoform_cli sculpt <scene> --part <id> --out <scene> [--resolution <mm>] [brush options and strokes, see usage_text]
//   isoform_cli shadowbox [<scene>] --out <scene> [--front ...] [--side ...] [--top ...] [--at x,y,z] [--json]
//   isoform_cli auto-skeleton <scene> --part <id> --out <scene> [--resolution <mm>] [--max-balls <n>] [--json]
//   isoform_cli curve-tube [<scene>] --out <scene> --stroke x,y,z;... [--radius <mm>] [--end-scale <s>] [--spacing <s>]
//      [--smoothing <n>] [--subtract] [--json]
//   isoform_cli repeat-along <scene> --part <id> --out <scene> --stroke x,y,z;... [--spacing <mm>] [--scale <s>] ...
//   isoform_cli retopology <scene> --part <id> --out <file.obj> [--method quadflow] [--resolution 0.5] [--budget 8000] ...
//   isoform_cli export-asset <scene> --part <id> --out <file.glb|file.obj> [retopology options] [--texture-size 1024]
//   isoform_cli nodes [--json]
//   isoform_cli plugins [--plugins <folder>] [--json]
//   isoform_cli validate <scene> [--json]
//   isoform_cli key <scene> --out <scene> [--part <id> --target <value> --key <time>:<value> ...] [animation options]
//   isoform_cli shadertoy <scene> --out <file.glsl> [camera options]
// Scenes are the editor's files (JSON). Rendering uses the viewport's renderer and generated code on a hidden window.

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glm/common.hpp>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "core/revolvemesh.h"
#include "core/surfacenets.h"
#include "gpu/glversion.h"

#include "asset/assetexport.h"
#include "cli/animationcommands.h"
#include "cli/curvetubecommand.h"
#include "cli/nodelisting.h"
#include "cli/offscreencontext.h"
#include "cli/plugincommands.h"
#include "cli/repeatcommand.h"
#include "cli/sceneviews.h"
#include "cli/shadowboxcommand.h"
#include "core/marchingtetrahedra.h"
#include "core/matcaps.h"
#include "core/nodelibrary.h"
#include "core/printcheck.h"
#include "core/samplingregion.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptmask.h"
#include "core/sculptpaint.h"
#include "core/shadergenerator.h"
#include "core/stlwriter.h"
#include "gpu/gl.h"
#include "gpu/retopologyrun.h"
#include "gpu/scenebounds.h"
#include "gpu/sculptbake.h"
#include "gpu/skeletonfit.h"
#include "gpu/surfacesampler.h"
#include "gpu/volumesampler.h"

namespace
{
using json = nlohmann::json;

constexpr int exit_problems = 1;
constexpr int exit_usage = 2;
constexpr int min_size = 16;
constexpr int max_size = 4096;
constexpr float percent = 100.0f;
constexpr int max_turntable_frames = 720;
constexpr float max_pitch_degrees = 90.0f;  // straight up or down has no "up" in the image

constexpr auto usage_text = R"(usage:
  isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--exact] [--matcap <name>] [--matcap-tint] [--print-check] [--time <s>] [--turntable <frames>]
      [--yaw <deg>] [--pitch <deg>] [--frame x,y,z,x,y,z] [--json]
  isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--format stl|<plugin format>] [--plugins <folder>] [--json]
  isoform_cli print-check <scene> [--min-wall 0.8] [--overhang 45] [--resolution 0.2] [--json]
    Reports what a 3D printer would struggle with: overhangs (surfaces facing down more than --overhang degrees from
    the vertical, away from the build plate at the model's lowest point) and walls thinner than --min-wall mm, each as
    patches with area, centre and box. render --print-check colours the same in the images (red overhang, blue thin).
  isoform_cli sdf-obj <scene> --part <id> [--part <id> ...] --out <file.obj> [--resolution 0.5]
  isoform_cli profile-obj <scene> --part <id> [--part <id> ...] --out <file.obj>
  isoform_cli sculpt <scene> --part <id> --out <scene> [--resolution <mm>] [--json]
      [--brush standard|clay|inflate|smooth|move|flatten|pinch|dam] [--radius <mm>] [--strength 0..1]
      [--falloff smooth|sharp|flat|linear] [--invert] [--symmetry xyz] [--stroke x,y,z;x,y,z;...] [--drag x,y,z]
      [--layer <name>|base] [--layer-strength <-1..2>] [--layer-visible 0|1] [--merge-layer]
      [--mask-stroke x,y,z;...] [--mask invert|clear|blur|cavity|edges|facing:x,y,z]
      [--color r,g,b] [--paint-stroke x,y,z;...] [--paint fill|clear]
    Converts the part to a sculpt object (unless it is one), then sculpts it: options apply to the strokes after them,
    --stroke points are world positions near the surface, --drag moves the surface at the stroke's first point
    (Move brush). --resolution is the cell size of a new conversion.
    --layer sends the strokes after it into a sculpt layer (made when missing; "base" for none); --layer-strength,
    --layer-visible and --merge-layer (into the base) act on that layer. A stroke shows its layer at strength 1 again.
    --mask-stroke paints a mask along the points (with --invert: erases it); masked parts are protected from the strokes
    after it. --mask changes the whole mask; facing masks the surface facing the world direction x,y,z.
    --paint-stroke paints --color (0..1 each, default white) along the points (with --invert: wipes it off); --paint
    fill paints the whole surface, clear removes the paint. Masked parts keep their paint.
  isoform_cli shadowbox [<scene>] --out <scene> [--front <points>] [--side <points>] [--top <points>] [--at x,y,z] [--json]
    Adds a ShadowBox: the shape whose front, side and top silhouettes are the given outlines (the intersection of
    three extruded Outline shapes, in a group). Points are "a,b[,rounding];..." with rounding -1 smooth, 0 (or left
    out) a sharp corner, r > 0 a rounded corner. --front is (x, z), --side (y, z), --top (x, y), all world mm.
    Silhouettes left out keep the default dome. Without <scene> it starts from an empty scene.
  isoform_cli auto-skeleton <scene> --part <id> --out <scene> [--resolution <mm>] [--max-balls <n>] [--json]
    Fits a Skeleton shape (balls joined by tapered links) to the part, so it can be posed: puts it right after the
    part and hides the part. --resolution is the sampling cell size (default as for sculpt), --max-balls at most 128.
  isoform_cli curve-tube [<scene>] --out <scene> --stroke x,y,z;x,y,z;... [--radius 2] [--end-scale 1] [--spacing 1]
      [--smoothing 2] [--subtract] [--json]
    Adds a tube along the stroke (world points of its middle line) as a Skeleton shape, like ZBrush's CurveTube:
    --radius at the start, --end-scale the end radius as a share of it, --spacing balls apart in radii, --smoothing
    evens out a wobbly stroke, --subtract carves a groove. Without <scene> it starts from an empty scene.
  isoform_cli repeat-along <scene> --part <id> --out <scene> --stroke x,y,z;x,y,z;... [--spacing 10] [--scale 1]
      [--end-scale 1] [--lift 0] [--smoothing 2] [--keep-rotation] [--subtract] [--json]
    Puts copies of the part along the stroke (world points on the surface), like ZBrush's Insert Multi Mesh curve:
    --spacing mm apart, --scale their size as a share of the part, --end-scale the last one's size as a share of the
    first, --lift mm off the surface. Each copy stands on the surface and turns along the stroke (--keep-rotation keeps
    the part's own turn). The copies go into a new group; --subtract carves them out.
  isoform_cli retopology <scene> --part <id> --out <file.obj> [--method fast|shape|adaptive|quadflow] [--resolution 0.5]
      [--budget 8000] [--segments 32] [--error 0.25] [--crease 40] [--passes 2] [--json]
    Runs the Retopology panel on a part or group and writes its polygons (sampled surface first, then profile parts).
    --resolution is the cell size, --error the local error in mm, --budget the runtime triangle ceiling.
  isoform_cli export-asset <scene> --part <id> --out <file.glb|file.obj> [retopology options] [--texture-size 1024] [--json]
    Retopologizes the part like the retopology command, unwraps it into non-overlapping UV charts and bakes
    --texture-size maps from the part's field: colour (with sculpt paint), normal, occlusion / roughness / metallic
    and curvature. .glb writes one glTF file with the maps inside (curvature beside it as <name>_curvature.png),
    .obj writes OBJ, MTL and the maps as PNG files.
  isoform_cli nodes [--json]
  isoform_cli plugins [--plugins <folder>] [--json]
    Lists the compiled plugins (default: the plugins folder next to the program) and the export formats they add.
  isoform_cli validate <scene> [--json]
  isoform_cli key <scene> --out <scene> [--part <id> --target <value> --key <time>:<value> [--key ...]]
      [--interpolation linear|smooth|step] [--clear] [--duration <s>] [--loop on|off] [--json]
    Sets animation keys. Targets: position, rotation, scale, shape.<parameter>, operation.<parameter>,
    modifier.<index>.<parameter> (0 is the bottom of the stack), material.<layer>.<parameter>, light.color, pose.<ball> (a Skeleton ball's rotation, which turns
    the balls hanging from it). A value is one number or x,y,z, e.g. --key 0:0,0,0 --key 2:0,0,40. --clear removes
    the part's keys first (only the target's when one is given).
  isoform_cli shadertoy <scene> --out <file.glsl> [--camera-target x,y,z] [--camera-distance <mm>] [--yaw <deg>] [--pitch <deg>]
    Writes a Shadertoy image tab. An animated scene plays with iTime.
render takes --time <s> to show an animated scene at that time, and --turntable <frames> to draw one turn around the
model in that many frames instead of the views (<scene>_turntable_000.png, ...), from the height of the three-quarter
view and with one camera, so the model keeps its size: for a turntable video.
--yaw turns the three-quarter view (and the turntable's start) about the vertical axis, --pitch sets its height above
the horizon. --frame frames that box (min and max corner, mm) instead of the model and keeps the camera as it is: give
the same box to every --time of an animation and the clip's camera stands still.
Scenes are Isoform scene files (JSON). Z is up, lengths are millimetres, angles degrees.
--matcap colours every surface from a MatCap image instead of lights and materials (clay_red, white_clay,
grey_skin, dark_wax, chrome, toon); --matcap-tint tints it with each surface's material colour.
Each view is framed tightly to the model; --size is the longer image side, the other follows the model's shape.
--exact skips the stored distances; it is a check for tests and comparisons, the pictures look the same.
)";

struct Arguments
{
   std::string command;
   std::string scene;
   std::vector<int> parts;
   std::string out;
   std::string views = "front,side,top,three_quarter";
   int size = 512;
   float resolution = 0.5f;
   bool grid = false;
   bool cost = false;
   bool exact = false;
   bool print_check = false;
   printcheck::Limits print_limits;
   std::string matcap;
   bool matcap_tint = false;
   bool json_output = false;
   bool resolution_given = false;
   int max_balls = max_skeleton_balls;
   RetopologyOptions retopology;
   int texture_size = 1024;                                        //!< export-asset: the texture size the UV charts are packed for
   std::vector<std::pair<std::string, std::string>> sculpt_steps;  //!< brush options and strokes, in the order given
   ShadowBoxRequest shadowbox;                                     //!< shadowbox only: the silhouettes and placement
   CurveTubeRequest curve_tube;                                    //!< curve-tube only
   RepeatRequest repeat;                                           //!< repeat-along only
   KeyRequest key;
   ShadertoyCamera camera;
   std::optional<float> time;           //!< render: the animation time to show
   int turntable_frames = 0;            //!< render: frames of one turn around the model instead of the views
   float yaw_degrees = 0.0f;            //!< render: turns the three-quarter view about the vertical axis
   std::optional<float> pitch_degrees;  //!< render: the three-quarter view's height above the horizon
   std::optional<Bounds> frame;         //!< render: the box to frame instead of the model
   std::string format;                  //!< export: stl or the id of a plugin export format
   std::string plugin_folder;           //!< export, plugins: where compiled plugins are; empty for next to the program
};

std::optional<Arguments> parseArguments(int argc, char** argv)
{
   if (argc < 2)
   {
      return std::nullopt;
   }
   Arguments arguments;
   arguments.command = argv[1];
   for (auto i = 2; i < argc; ++i)
   {
      const std::string argument = argv[i];
      const auto has_value = (i + 1) < argc;
      if ((argument == "--gl") && has_value)
      {
         // "--gl 41" renders with OpenGL 4.1 core, as on macOS; must come before the first context is made
         if (std::string_view(argv[++i]) == "41")
         {
            glversion::forcePortable();
         }
      }
      else if ((argument == "--out") && has_value)
      {
         arguments.out = argv[++i];
      }
      else if (argument == "--part" &&
               (arguments.command == "revolve-obj" || arguments.command == "profile-obj" || arguments.command == "sdf-obj" ||
                arguments.command == "sculpt" || arguments.command == "auto-skeleton" || arguments.command == "key" ||
                arguments.command == "retopology" || arguments.command == "export-asset" || arguments.command == "repeat-along") &&
               has_value)
      {
         const std::string value = argv[++i];
         int id = 0;
         const auto end = value.data() + value.size();
         auto parsed = std::from_chars(value.data(), end, id);
         if (parsed.ec != std::errc{} || parsed.ptr != end || id <= 0)
         {
            return std::nullopt;
         }
         arguments.parts.push_back(id);
      }
      else if ((arguments.command == "export") && (argument == "--format") && has_value)
      {
         arguments.format = argv[++i];
      }
      else if (((arguments.command == "export") || (arguments.command == "plugins")) && (argument == "--plugins") && has_value)
      {
         arguments.plugin_folder = argv[++i];
      }
      else if ((argument == "--views") && has_value)
      {
         arguments.views = argv[++i];
      }
      else if ((argument == "--size") && has_value)
      {
         arguments.size = std::atoi(argv[++i]);
      }
      else if ((argument == "--resolution") && has_value)
      {
         arguments.resolution = std::strtof(argv[++i], nullptr);
         arguments.resolution_given = true;
      }
      else if ((arguments.command == "export-asset") && (argument == "--texture-size") && has_value)
      {
         arguments.texture_size = std::atoi(argv[++i]);
      }
      else if (((arguments.command == "retopology") || (arguments.command == "export-asset")) && has_value &&
               ((argument == "--method") || (argument == "--budget") || (argument == "--segments") || (argument == "--error") ||
                (argument == "--crease") || (argument == "--passes")))
      {
         const std::string value = argv[++i];
         auto& options = arguments.retopology;
         if (argument == "--method")
         {
            static constexpr std::array<const char*, 4> methods = {"fast", "shape", "adaptive", "quadflow"};
            const auto found = std::ranges::find(methods, value);
            if (found == methods.end())
            {
               return std::nullopt;
            }
            options.method = static_cast<int>(found - methods.begin());
         }
         else if (argument == "--budget")
         {
            options.budget = static_cast<size_t>(std::max(4, std::atoi(value.c_str())));
         }
         else if (argument == "--segments")
         {
            options.segments = std::clamp(std::atoi(value.c_str()) / 8 * 8, 8, 96);
         }
         else if (argument == "--error")
         {
            options.deviation = std::strtof(value.c_str(), nullptr);
         }
         else if (argument == "--crease")
         {
            options.crease = std::strtof(value.c_str(), nullptr);
         }
         else
         {
            options.passes = std::clamp(std::atoi(value.c_str()), 0, 8);
         }
      }
      else if ((arguments.command == "sculpt") && ((argument == "--invert") || (argument == "--merge-layer")))
      {
         arguments.sculpt_steps.emplace_back(argument, "");
      }
      else if ((arguments.command == "sculpt") && has_value &&
               ((argument == "--brush") || (argument == "--radius") || (argument == "--strength") || (argument == "--falloff") ||
                (argument == "--symmetry") || (argument == "--stroke") || (argument == "--drag") || (argument == "--layer") ||
                (argument == "--layer-strength") || (argument == "--layer-visible") || (argument == "--mask") ||
                (argument == "--mask-stroke") || (argument == "--color") || (argument == "--paint") || (argument == "--paint-stroke")))
      {
         arguments.sculpt_steps.emplace_back(argument, argv[++i]);
      }
      else if ((arguments.command == "shadowbox") && has_value &&
               ((argument == "--front") || (argument == "--side") || (argument == "--top") || (argument == "--at")))
      {
         std::string& target = (argument == "--front")  ? arguments.shadowbox.front
                               : (argument == "--side") ? arguments.shadowbox.side
                               : (argument == "--top")  ? arguments.shadowbox.top
                                                        : arguments.shadowbox.position;
         target = argv[++i];
      }
      else if ((arguments.command == "auto-skeleton") && (argument == "--max-balls") && has_value)
      {
         arguments.max_balls = std::atoi(argv[++i]);
      }
      else if ((arguments.command == "curve-tube") && (argument == "--subtract"))
      {
         arguments.curve_tube.subtract = true;
      }
      else if ((arguments.command == "curve-tube") && has_value &&
               ((argument == "--stroke") || (argument == "--radius") || (argument == "--end-scale") || (argument == "--spacing") ||
                (argument == "--smoothing")))
      {
         const std::string value = argv[++i];
         curvetube::Settings& settings = arguments.curve_tube.settings;
         if (argument == "--stroke")
         {
            arguments.curve_tube.stroke = value;
         }
         else if (argument == "--smoothing")
         {
            settings.smoothing = std::atoi(value.c_str());
         }
         else
         {
            float& target = (argument == "--radius")      ? settings.radius
                            : (argument == "--end-scale") ? settings.end_scale
                                                          : settings.spacing;
            target = std::strtof(value.c_str(), nullptr);
         }
      }
      else if ((arguments.command == "repeat-along") && ((argument == "--subtract") || (argument == "--keep-rotation")))
      {
         (argument == "--subtract") ? (arguments.repeat.subtract = true) : (arguments.repeat.settings.follow_curve = false);
      }
      else if ((arguments.command == "repeat-along") && has_value &&
               ((argument == "--stroke") || (argument == "--spacing") || (argument == "--scale") || (argument == "--end-scale") ||
                (argument == "--lift") || (argument == "--smoothing")))
      {
         const std::string value = argv[++i];
         curverepeat::Settings& settings = arguments.repeat.settings;
         if (argument == "--stroke")
         {
            arguments.repeat.stroke = value;
         }
         else if (argument == "--smoothing")
         {
            settings.smoothing = std::atoi(value.c_str());
         }
         else
         {
            float& target = (argument == "--spacing")     ? settings.spacing
                            : (argument == "--scale")     ? settings.scale
                            : (argument == "--end-scale") ? settings.end_scale
                                                          : settings.lift;
            target = std::strtof(value.c_str(), nullptr);
         }
      }
      else if ((arguments.command == "key") && has_value && (argument == "--target"))
      {
         arguments.key.target = argv[++i];
      }
      else if ((arguments.command == "key") && has_value && (argument == "--key"))
      {
         arguments.key.keys.emplace_back(argv[++i]);
      }
      else if ((arguments.command == "key") && has_value && (argument == "--interpolation"))
      {
         arguments.key.interpolation = argv[++i];
      }
      else if ((arguments.command == "key") && has_value && (argument == "--duration"))
      {
         arguments.key.duration = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "key") && has_value && (argument == "--loop"))
      {
         const std::string value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         arguments.key.loop = (value == "on");
      }
      else if ((arguments.command == "key") && (argument == "--clear"))
      {
         arguments.key.clear = true;
      }
      else if ((arguments.command == "render") && has_value && (argument == "--turntable"))
      {
         arguments.turntable_frames = std::atoi(argv[++i]);
         if ((arguments.turntable_frames < 1) || (arguments.turntable_frames > max_turntable_frames))
         {
            return std::nullopt;
         }
      }
      else if ((arguments.command == "render") && has_value && (argument == "--time"))
      {
         arguments.time = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "render") && has_value && (argument == "--yaw"))
      {
         arguments.yaw_degrees = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "render") && has_value && (argument == "--pitch"))
      {
         arguments.pitch_degrees = std::strtof(argv[++i], nullptr);
         if (std::abs(*arguments.pitch_degrees) >= max_pitch_degrees)
         {
            return std::nullopt;
         }
      }
      else if ((arguments.command == "render") && has_value && (argument == "--frame"))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 6))
         {
            return std::nullopt;
         }
         const glm::vec3 first((*numbers)[0], (*numbers)[1], (*numbers)[2]);
         const glm::vec3 second((*numbers)[3], (*numbers)[4], (*numbers)[5]);
         arguments.frame = Bounds{glm::min(first, second), glm::max(first, second)};
      }
      else if ((arguments.command == "shadertoy") && has_value && (argument == "--camera-target"))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 3))
         {
            return std::nullopt;
         }
         arguments.camera.target = glm::vec3((*numbers)[0], (*numbers)[1], (*numbers)[2]);
      }
      else if ((arguments.command == "shadertoy") && has_value && (argument == "--camera-distance"))
      {
         arguments.camera.distance = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "shadertoy") && has_value && (argument == "--yaw"))
      {
         arguments.camera.yaw_degrees = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "shadertoy") && has_value && (argument == "--pitch"))
      {
         arguments.camera.pitch_degrees = std::strtof(argv[++i], nullptr);
      }
      else if (argument == "--grid")
      {
         arguments.grid = true;
      }
      else if (argument == "--cost")
      {
         arguments.cost = true;
      }
      else if (argument == "--print-check")
      {
         arguments.print_check = true;
      }
      else if ((argument == "--min-wall") && has_value)
      {
         arguments.print_limits.min_wall_mm = std::strtof(argv[++i], nullptr);
      }
      else if ((argument == "--overhang") && has_value)
      {
         arguments.print_limits.overhang_degrees = std::strtof(argv[++i], nullptr);
      }
      else if (argument == "--exact")
      {
         arguments.exact = true;
      }
      else if ((argument == "--matcap") && has_value)
      {
         arguments.matcap = argv[++i];
      }
      else if (argument == "--matcap-tint")
      {
         arguments.matcap_tint = true;
      }
      else if (argument == "--json")
      {
         arguments.json_output = true;
      }
      else if (arguments.scene.empty() && !argument.starts_with("--"))
      {
         arguments.scene = argument;
      }
      else
      {
         std::fprintf(stderr, "unknown argument: %s\n", argument.c_str());
         return std::nullopt;
      }
   }
   return arguments;
}

std::optional<std::vector<SceneView>> parseViews(const std::string& list)
{
   std::vector<SceneView> views;
   std::size_t start = 0;
   while (start <= list.size())
   {
      const auto end = std::min(list.find(',', start), list.size());
      const auto name = list.substr(start, end - start);
      const auto view = sceneViewFromName(name);
      if (!view)
      {
         std::fprintf(stderr, "unknown view: %s\n", name.c_str());
         return std::nullopt;
      }
      views.push_back(*view);
      start = end + 1;
   }
   return views;
}

constexpr std::array<const char*, 4> cost_kinds = {"view_ray", "shadows", "normals_and_occlusion", "glass"};
constexpr std::size_t printed_part_costs = 15;

json costJson(const ViewCost& cost)
{
   json evaluations;
   json parts;
   for (auto kind = 0u; kind < cost_kinds.size(); ++kind)
   {
      evaluations[cost_kinds.at(kind)] = cost.evaluations.at(kind);
      parts[cost_kinds.at(kind)] = cost.parts.at(kind);
   }
   auto per_part = json::array();
   for (const auto& part : cost.per_part)
   {
      per_part.push_back({{"id", part.id}, {"name", part.name}, {"share", part.share}, {"time_share", part.time_share}});
   }
   auto per_top_part = json::array();
   for (const auto& part : cost.per_top_part)
   {
      per_top_part.push_back({{"id", part.id}, {"name", part.name}, {"share", part.share}, {"time_share", part.time_share}});
   }
   return {
      {"evaluations_per_pixel", evaluations},
      {"parts_per_pixel", parts},
      {"parts_image", cost.parts_path.generic_string()},
      {"per_top_part", per_top_part},
      {"per_part", per_part}
   };
}

void printCost(const ViewCost& cost)
{
   std::printf(
      "  scene evaluations per model pixel: view ray %.0f, shadows %.0f, normals and occlusion %.0f, glass %.0f\n",
      cost.evaluations[0],
      cost.evaluations[1],
      cost.evaluations[2],
      cost.evaluations[3]
   );
   std::printf(
      "  parts computed per model pixel:    view ray %.0f, shadows %.0f, normals and occlusion %.0f, glass %.0f\n",
      cost.parts[0],
      cost.parts[1],
      cost.parts[2],
      cost.parts[3]
   );
   std::printf("  coloured by parts computed: %s\n", cost.parts_path.generic_string().c_str());
   const auto print_parts = [](const char* heading, const std::vector<PartCost>& parts, std::size_t limit)
   {
      std::printf("  %s (share of GPU time, share of computations):\n", heading);
      for (auto i = 0u; (i < parts.size()) && (i < limit); ++i)
      {
         const auto& part = parts[i];
         std::printf("    %5.1f%%  %5.1f%%  %s (id %d)\n", part.time_share * percent, part.share * percent, part.name.c_str(), part.id);
      }
   };
   print_parts("by top-level object", cost.per_top_part, cost.per_top_part.size());
   print_parts("most expensive single parts", cost.per_part, printed_part_costs);
}

json boundsJson(const Bounds& bounds)
{
   const auto size = bounds.max - bounds.min;
   return {
      {"min", {bounds.min.x, bounds.min.y, bounds.min.z}},
      {"max", {bounds.max.x, bounds.max.y, bounds.max.z}},
      {"size", {size.x, size.y, size.z}},
   };
}

/// a scene file read and checked: the scene, plus every problem the check, the loader and the generator found
struct LoadedScene
{
   Scene scene;
   std::vector<std::string> problems;
   bool loaded = false;
};

LoadedScene loadAndCheck(const std::string& path, const NodeLibrary& library)
{
   LoadedScene result;
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      result.problems.push_back("cannot open " + path);
      return result;
   }
   const auto data = json::parse(stream, nullptr, false);
   if (data.is_discarded())
   {
      result.problems.push_back(path + " is not valid JSON");
      return result;
   }
   result.problems = checkSceneJson(data, library);
   std::string error;
   result.loaded = sceneFromJson(data, library, result.scene, error);
   if (!result.loaded)
   {
      result.problems.push_back(error);
      return result;
   }
   for (const auto& message : generateSceneCode(result.scene, library, ParameterBinding::Live).errors)
   {
      result.problems.push_back(message);
   }
   for (const auto& track : result.scene.animation.tracks)
   {
      if (const auto problem = animation::checkTarget(result.scene, library, track.object_id, track.target); !problem.empty())
      {
         result.problems.push_back("animation track: " + problem);
      }
   }
   return result;
}

void printProblems(const std::vector<std::string>& problems)
{
   for (const auto& problem : problems)
   {
      std::printf("problem: %s\n", problem.c_str());
   }
}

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

std::expected<size_t, std::string>
sampleParts(std::ostream& out, const Scene& scene, const NodeLibrary& library, const Arguments& args, const std::string& mtl)
{
   if (!(args.resolution >= 0.01f && args.resolution <= 100.f))
   {
      return std::unexpected("Invalid grid spacing");
   }
   OffscreenContext context;
   VolumeSampler sampler;
   std::string error;
   if (!context.create(error) || !sampler.initialize(error))
   {
      return std::unexpected(error);
   }
   out << "mtllib " << mtl << "\n";
   ObjWriter writer;
   size_t count = 0;
   const auto search = surfaceSearchBox(scene);
   for (int id : args.parts)
   {
      auto* part = scene.find(id);
      if (!part || std::count(args.parts.begin(), args.parts.end(), id) > 1)
      {
         return std::unexpected("Unknown or duplicate part");
      }
      auto code = generateObjectCode(scene, library, id);
      if (!code.errors.empty())
      {
         return std::unexpected(code.errors.front());
      }
      auto bounds = sampler.findBounds(code, search, error);
      if (!bounds)
      {
         return std::unexpected(part->name + ": no bounds " + error);
      }
      const float step = args.resolution;
      auto grid = gridAround(*bounds, step);
      if (sampleCount(grid) > 80000000)
      {
         return std::unexpected(part->name + ": too many samples");
      }
      if (!sampler.sample(code, grid, error))
      {
         return std::unexpected(error);
      }
      size_t adjusted = 0;
      auto m = surfaceNets(std::move(grid), &adjusted);
      if (adjusted)
      {
         std::cerr << part->name << ": adjusted " << adjusted << " ambiguous samples\n";
      }
      if (!m)
      {
         return std::unexpected(part->name + ": " + m.error());
      }
      if (!writer.append(out, *m, glm::mat4(1), id, part->name, true))
      {
         return std::unexpected(part->name + ": invalid geometry");
      }
      std::cerr << part->name << " " << step << " mm, " << m->faces.size() << " quads\n";
      count += m->faces.size();
   }
   return count;
}

std::optional<glm::vec3> parsePoint(const std::string& text)
{
   glm::vec3 point{0.0f};
   std::istringstream stream(text);
   char comma = 0;
   if (!(stream >> point.x >> comma >> point.y >> comma >> point.z))
   {
      return std::nullopt;
   }
   return point;
}

std::optional<sculpt::Brush> brushFromName(const std::string& name)
{
   static const std::pair<const char*, sculpt::Brush> names[] = {
      {"standard", sculpt::Brush::Standard},
      {"clay", sculpt::Brush::ClayBuildup},
      {"inflate", sculpt::Brush::Inflate},
      {"smooth", sculpt::Brush::Smooth},
      {"move", sculpt::Brush::Move},
      {"flatten", sculpt::Brush::Flatten},
      {"pinch", sculpt::Brush::Pinch},
      {"dam", sculpt::Brush::DamStandard},
   };
   for (const auto& [text, brush] : names)
   {
      if (name == text)
      {
         return brush;
      }
   }
   return std::nullopt;
}

std::optional<sculpt::Falloff> falloffFromName(const std::string& name)
{
   for (int i = 0; i < sculpt::falloff_count; ++i)
   {
      std::string candidate = sculpt::falloffName(static_cast<sculpt::Falloff>(i));
      std::transform(
         candidate.begin(), candidate.end(), candidate.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); }
      );
      if (candidate == name)
      {
         return static_cast<sculpt::Falloff>(i);
      }
   }
   return std::nullopt;
}

/// returns the share of the grid's samples near the surface that the mask protects (counted half for half masked)
double maskedShare(const SparseGrid<std::uint8_t>& mask, const VoxelVolume& volume)
{
   if (!mask.matches(volume))
   {
      return 0.0;
   }
   double masked = 0.0;
   double near = 0.0;
   for (int z = 0; z < volume.size.z; ++z)
   {
      for (int y = 0; y < volume.size.y; ++y)
      {
         for (int x = 0; x < volume.size.x; ++x)
         {
            if (std::abs(volume.at({x, y, z})) <= volume.cell_size)
            {
               near += 1.0;
               masked += mask.at({x, y, z}) / 255.0;
            }
         }
      }
   }
   return (near > 0.0) ? masked / near : 0.0;
}

/// returns the share of the grid's samples near the surface that the paint covers
double paintedShare(const SparseGrid<std::uint32_t>& paint, const VoxelVolume& volume)
{
   return maskedShare(sculptpaint::channel(paint, 3), volume);
}

/// converts a part to a sculpt object and applies the strokes given on the command line
int runSculpt(const Arguments& arguments, const NodeLibrary& library)
{
   if ((arguments.parts.size() != 1) || arguments.out.empty())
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
   Scene& scene = loaded.scene;
   const int id = arguments.parts.front();
   const SceneObject* part = scene.find(id);
   if (part == nullptr)
   {
      std::fprintf(stderr, "no part with id %d\n", id);
      return exit_problems;
   }

   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto clock = std::chrono::steady_clock::now;
   const auto milliseconds = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
   double convert_ms = 0.0;
   if (part->kind != SceneObject::Kind::Volume)
   {
      const auto start = clock();
      if (!convertToSculpt(sampler, scene, library, id, arguments.resolution_given ? arguments.resolution : 0.0f, error))
      {
         std::fprintf(stderr, "%s\n", error.c_str());
         return exit_problems;
      }
      convert_ms = milliseconds(clock() - start);
   }

   SceneObject& object = *scene.find(id);
   const glm::mat4 to_object = glm::inverse(scene.worldMatrix(id));
   const auto local = [&](const glm::vec3& point) { return glm::vec3(to_object * glm::vec4(point, 1.0f)); };
   sculpt::BrushSettings settings;
   glm::vec3 paint_color(1.0f);
   int strokes = 0;
   int dabs = 0;
   double sculpt_ms = 0.0;
   double slowest_dab_ms = 0.0;
   std::optional<sculpt::Stroke> last_stroke;
   for (const auto& [option, value] : arguments.sculpt_steps)
   {
      const auto bad = [&]()
      {
         std::fprintf(stderr, "bad value for %s: %s\n", option.c_str(), value.c_str());
         return exit_usage;
      };
      if (option == "--brush")
      {
         const auto brush = brushFromName(value);
         if (!brush)
         {
            return bad();
         }
         settings.brush = *brush;
      }
      else if (option == "--radius")
      {
         settings.radius_mm = std::strtof(value.c_str(), nullptr);
         if (!(settings.radius_mm > 0.0f))
         {
            return bad();
         }
      }
      else if (option == "--strength")
      {
         settings.strength = std::strtof(value.c_str(), nullptr);
      }
      else if (option == "--falloff")
      {
         const auto falloff = falloffFromName(value);
         if (!falloff)
         {
            return bad();
         }
         settings.falloff = *falloff;
      }
      else if (option == "--invert")
      {
         settings.invert = !settings.invert;
      }
      else if (option == "--symmetry")
      {
         settings.symmetry =
            glm::bvec3(value.find('x') != std::string::npos, value.find('y') != std::string::npos, value.find('z') != std::string::npos);
      }
      else if (option == "--layer")
      {
         SculptLayers& layers = object.sculpt_layers;
         layers.active = (value == "base") ? -1 : sculptlayers::find(layers, value);
         if ((value != "base") && (layers.active < 0))
         {
            sculptlayers::add(layers, object.volume, value);
         }
      }
      else if ((option == "--layer-strength") || (option == "--layer-visible") || (option == "--merge-layer"))
      {
         SculptLayers& layers = object.sculpt_layers;
         if (layers.active < 0)
         {
            std::fprintf(stderr, "%s needs a --layer before it\n", option.c_str());
            return exit_usage;
         }
         if (option == "--layer-strength")
         {
            sculptlayers::setStrength(layers, object.volume, layers.active, std::strtof(value.c_str(), nullptr));
         }
         else if (option == "--layer-visible")
         {
            sculptlayers::setVisible(layers, object.volume, layers.active, value != "0");
         }
         else
         {
            sculptlayers::merge(layers, object.volume, layers.active);
         }
      }
      else if (option == "--mask-stroke")
      {
         if (!object.sculpt_mask.matches(*object.volume))
         {
            object.sculpt_mask = SparseGrid<std::uint8_t>::matching(*object.volume);
         }
         sculptmask::MaskStroke stroke(object.volume, settings);
         std::istringstream points(value);
         std::string text;
         while (std::getline(points, text, ';'))
         {
            const auto point = parsePoint(text);
            if (!point)
            {
               return bad();
            }
            stroke.moveTo(object.sculpt_mask, local(*point));
         }
      }
      else if (option == "--color")
      {
         const auto color = parsePoint(value);
         if (!color)
         {
            return bad();
         }
         paint_color = glm::clamp(*color, glm::vec3(0.0f), glm::vec3(1.0f));
      }
      else if (option == "--paint-stroke")
      {
         sculptpaint::PaintStroke stroke(object.volume, settings, paint_color);
         std::istringstream points(value);
         std::string text;
         while (std::getline(points, text, ';'))
         {
            const auto point = parsePoint(text);
            if (!point)
            {
               return bad();
            }
            stroke.moveTo(object.sculpt_paint, local(*point), object.sculpt_mask);
         }
      }
      else if (option == "--paint")
      {
         if (value == "fill")
         {
            object.sculpt_paint = sculptpaint::filled(object.sculpt_paint, *object.volume, paint_color, object.sculpt_mask);
         }
         else if (value == "clear")
         {
            object.sculpt_paint = {};
         }
         else
         {
            return bad();
         }
      }
      else if (option == "--mask")
      {
         const VoxelVolume& volume = *object.volume;
         if (value == "invert")
         {
            object.sculpt_mask = sculptmask::inverted(object.sculpt_mask, volume);
         }
         else if (value == "clear")
         {
            object.sculpt_mask = {};
         }
         else if (value == "blur")
         {
            object.sculpt_mask = sculptmask::blurred(object.sculpt_mask, volume);
         }
         else if (value == "cavity")
         {
            object.sculpt_mask = sculptmask::fromCavity(volume);
         }
         else if (value == "edges")
         {
            object.sculpt_mask = sculptmask::fromEdges(volume);
         }
         else if (value.starts_with("facing:"))
         {
            const auto direction = parsePoint(value.substr(7));
            if (!direction || (glm::length(*direction) == 0.0f))
            {
               return bad();
            }
            object.sculpt_mask = sculptmask::fromFacing(volume, glm::mat3(to_object) * *direction);
         }
         else
         {
            return bad();
         }
      }
      else if (option == "--stroke")
      {
         sculptlayers::prepareStroke(object.sculpt_layers, object.volume);
         sculpt::Stroke stroke(object.volume, settings, object.sculpt_mask);
         std::istringstream points(value);
         std::string text;
         while (std::getline(points, text, ';'))
         {
            const auto point = parsePoint(text);
            if (!point)
            {
               return bad();
            }
            const int before = stroke.dabCount();
            const auto start = clock();
            stroke.moveTo(local(*point));
            const double spent = milliseconds(clock() - start);
            sculpt_ms += spent;
            if (stroke.dabCount() > before)
            {
               slowest_dab_ms = std::max(slowest_dab_ms, spent / (stroke.dabCount() - before));
            }
         }
         const auto before = object.volume;
         sculpt::commitStroke(object, *before, stroke.volume());
         dabs += stroke.dabCount();
         ++strokes;
         last_stroke.emplace(std::move(stroke));
      }
      else if (option == "--drag")
      {
         const auto offset = parsePoint(value);
         if (!offset || !last_stroke || (last_stroke->settings().brush != sculpt::Brush::Move))
         {
            return bad();
         }
         const auto start = clock();
         last_stroke->drag(glm::vec3(to_object * glm::vec4(*offset, 0.0f)));
         last_stroke->finish();
         const double spent = milliseconds(clock() - start);
         sculpt_ms += spent;
         slowest_dab_ms = std::max(slowest_dab_ms, spent);
         const auto before = object.volume;
         sculpt::commitStroke(object, *before, last_stroke->volume());
         ++dabs;
      }
   }

   if (!saveScene(arguments.out, scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const VoxelVolume& volume = *object.volume;
   json layers = json::array();
   for (const SculptLayer& layer : object.sculpt_layers.layers)
   {
      layers.push_back({{"name", layer.name}, {"strength", layer.strength}, {"visible", layer.visible}});
   }
   if (arguments.json_output)
   {
      std::cout << json{
                      {"ok", true},
                      {"grid", {volume.size.x, volume.size.y, volume.size.z}},
                      {"cell_size_mm", volume.cell_size},
                      {"convert_ms", convert_ms},
                      {"strokes", strokes},
                      {"dabs", dabs},
                      {"sculpt_ms", sculpt_ms},
                      {"slowest_dab_ms", slowest_dab_ms},
                      {"layers", layers},
                      {"masked_share", maskedShare(object.sculpt_mask, volume)},
                      {"painted_share", paintedShare(object.sculpt_paint, volume)},
                   }
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "grid %d x %d x %d, cell %.3g mm; converted in %.0f ms; %d strokes, %d dabs in %.1f ms (slowest dab %.2f ms)\n",
         volume.size.x,
         volume.size.y,
         volume.size.z,
         volume.cell_size,
         convert_ms,
         strokes,
         dabs,
         sculpt_ms,
         slowest_dab_ms
      );
   }
   return EXIT_SUCCESS;
}

/// fits a skeleton to a part and saves the scene with the Skeleton shape next to the hidden part
int runAutoSkeleton(const Arguments& arguments, const NodeLibrary& library)
{
   if ((arguments.parts.size() != 1) || arguments.out.empty() || (arguments.max_balls < min_skeleton_balls) ||
       (arguments.max_balls > max_skeleton_balls))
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
   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   autoskeleton::Settings settings;
   settings.max_balls = arguments.max_balls;
   const auto start = std::chrono::steady_clock::now();
   const auto conversion = convertToSkeleton(
      sampler, loaded.scene, library, arguments.parts.front(), arguments.resolution_given ? arguments.resolution : 0.0f, settings, error
   );
   const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   if (!conversion)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   if (!saveScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto& fit = conversion->fit;
   if (arguments.json_output)
   {
      std::cout << json{
                      {"ok", true},
                      {"id", conversion->object_id},
                      {"balls", fit.balls.size()},
                      {"blend_mm", fit.blend},
                      {"overlap", fit.overlap},
                      {"disconnected_parts", fit.disconnected_parts},
                      {"cell_size_mm", conversion->cell_size},
                      {"ms", ms},
                   }
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "skeleton %d: %zu balls, overlap with the part %.0f %%, %d gaps bridged, %.0f ms\n",
         conversion->object_id,
         fit.balls.size(),
         percent * fit.overlap,
         fit.disconnected_parts,
         ms
      );
   }
   return EXIT_SUCCESS;
}

int runRender(const Arguments& arguments, const NodeLibrary& library)
{
   const auto views = parseViews(arguments.views);
   if (!arguments.matcap.empty() && !isMatcap(arguments.matcap))
   {
      std::fprintf(stderr, "unknown MatCap: %s\n", arguments.matcap.c_str());
      return exit_usage;
   }
   if (!views || arguments.out.empty() || (arguments.size < min_size) || (arguments.size > max_size))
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
   if (arguments.time)
   {
      animation::apply(loaded.scene, library, animation::sceneTime(loaded.scene.animation, *arguments.time));
   }

   std::string error;
   OffscreenContext context;
   if (!context.create(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   SceneRenderOptions options;
   options.views = *views;
   options.turntable_frames = arguments.turntable_frames;
   options.yaw_degrees = arguments.yaw_degrees;
   options.pitch_degrees = arguments.pitch_degrees;
   options.frame = arguments.frame;
   options.size = arguments.size;
   options.show_grid = arguments.grid;
   options.cost = arguments.cost;
   options.print_check = arguments.print_check;
   options.print_limits = arguments.print_limits;
   options.exact = arguments.exact;
   options.matcap = arguments.matcap;
   options.matcap_tint = arguments.matcap_tint;
   options.folder = arguments.out;
   options.file_prefix = std::filesystem::path(arguments.scene).stem().string();
   SceneRenderResult result;
   if (!renderSceneViews(loaded.scene, library, options, result, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }

   // a view that shows nothing means the model is empty or out of frame: report it, so scripts notice
   for (const auto& view : result.views)
   {
      if (view.coverage <= 0.0f)
      {
         loaded.problems.push_back(std::string("the ") + view.name + " view shows nothing");
      }
   }
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;

   if (arguments.json_output)
   {
      auto views_json = json::array();
      for (const auto& view : result.views)
      {
         json view_json{{"view", view.name}, {"path", view.path.generic_string()}, {"coverage", view.coverage}, {"seconds", view.seconds}};
         if (view.cost)
         {
            view_json["cost"] = costJson(*view.cost);
         }
         views_json.push_back(view_json);
      }
      json output{{"views", views_json}, {"problems", loaded.problems}};
      output["bounds_mm"] = result.bounds ? boundsJson(*result.bounds) : json();
      std::cout << output.dump(1) << "\n";
      return status;
   }
   printProblems(loaded.problems);
   if (result.bounds)
   {
      const auto size = result.bounds->max - result.bounds->min;
      std::printf("size: %.1f x %.1f x %.1f mm (X, Y, Z)\n", size.x, size.y, size.z);
   }
   if (result.bake)
   {
      std::printf(
         "stored distance field: %zu bricks, samples %.3f mm apart, %.2f s\n",
         result.bake->bricks,
         result.bake->sample_spacing_mm,
         result.bake->seconds
      );
   }
   for (const auto& view : result.views)
   {
      std::printf(
         "%s: %s (model covers %.0f%%, drawn in %.2f s)\n",
         view.name.c_str(),
         view.path.generic_string().c_str(),
         view.coverage * percent,
         view.seconds
      );
      if (view.cost)
      {
         printCost(*view.cost);
      }
   }
   return status;
}

int runKey(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty() || (arguments.parts.size() > 1))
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
   KeyRequest request = arguments.key;
   request.part = arguments.parts.empty() ? 0 : arguments.parts.front();
   auto problem = applyKeyRequest(loaded.scene, library, request);
   std::string error;
   if (problem.empty() && !saveScene(arguments.out, loaded.scene, library, error))
   {
      problem = error;
   }
   const Animation& animation = loaded.scene.animation;
   std::size_t keys = 0;
   for (const auto& track : animation.tracks)
   {
      keys += track.keys.size();
   }
   if (arguments.json_output)
   {
      std::cout << json{{"ok", problem.empty()},
                        {"problem", problem},
                        {"tracks", animation.tracks.size()},
                        {"keys", keys},
                        {"duration", animation.duration},
                        {"loop", animation.loop}}
                      .dump(1)
                << "\n";
   }
   else if (!problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
   }
   else
   {
      std::printf("%zu tracks, %zu keys, %.2f s%s\n", animation.tracks.size(), keys, animation.duration, animation.loop ? ", looping" : "");
   }
   return problem.empty() ? EXIT_SUCCESS : exit_problems;
}

int runShadertoy(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty())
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
   // measured boxes, as the render command and the editor use them: far parts are skipped and Twist or Taper do not
   // darken the floor's shadows. Without a graphics driver the export works without them.
   std::string error;
   OffscreenContext context;
   SceneBounds bounds;
   const auto measured = context.create(error) && loadGlFunctions(error);
   if (measured)
   {
      bounds.measureAll(loaded.scene, library);
   }
   else
   {
      std::fprintf(stderr, "exporting without measured boxes, which makes the shader slower: %s\n", error.c_str());
   }
   const auto problem = writeShadertoy(
      loaded.scene, library, arguments.camera, arguments.out, measured ? &bounds.objectBounds() : nullptr, bounds.sceneBounds()
   );
   if (!problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
      return exit_problems;
   }
   if (arguments.json_output)
   {
      std::cout << json{{"path", arguments.out}, {"animated", !loaded.scene.animation.tracks.empty()}, {"problems", loaded.problems}}.dump(1
                   )
                << "\n";
   }
   else
   {
      printProblems(loaded.problems);
      std::printf("%s%s\n", arguments.out.c_str(), loaded.scene.animation.tracks.empty() ? "" : " (animated)");
   }
   return loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
}

// More samples than this would need several gigabytes; the editor's dialog warns at the same size.
constexpr double max_samples = 512.0e6;
constexpr float min_resolution_mm = 0.05f;
constexpr float max_resolution_mm = 10.0f;

int runExport(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty() || (arguments.resolution < min_resolution_mm) || (arguments.resolution > max_resolution_mm))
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

   std::string error;
   OffscreenContext context;
   if (!context.create(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   VolumeSampler sampler;
   if (!sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   // live values: long point lists and texts are more than a shader's constant data holds
   const GeneratedScene code = generateSceneCode(loaded.scene, library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled);
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "the scene has no surface to export: %s\n", error.c_str());
      return exit_problems;
   }

   DistanceGrid grid = gridAround(*bounds, arguments.resolution);
   if (sampleCount(grid) > max_samples)
   {
      std::fprintf(stderr, "the grid would have %.0f million samples: use a coarser --resolution\n", sampleCount(grid) / 1.0e6);
      return exit_problems;
   }
   Mesh mesh;
   if (!sampler.mesh(code, grid, mesh, error))
   {
      std::fprintf(stderr, "could not sample the shape: %s\n", error.c_str());
      return exit_problems;
   }
   if (mesh.triangleCount() == 0)
   {
      std::fprintf(stderr, "the shape produced no triangles\n");
      return exit_problems;
   }
   const bool written = (arguments.format.empty() || (arguments.format == "stl"))
                           ? writeStl(arguments.out, mesh, error)
                           : writeWithPlugin(pluginFolderOrDefault(arguments.plugin_folder), arguments.format, mesh, arguments.out, error);
   if (!written)
   {
      std::fprintf(stderr, "could not write %s: %s\n", arguments.out.c_str(), error.c_str());
      return exit_problems;
   }

   // The size comes from the mesh, so it is the model's own size and not the sampled box around it.
   glm::vec3 low(mesh.positions.front());
   glm::vec3 high(low);
   for (const auto& point : mesh.positions)
   {
      low = glm::min(low, point);
      high = glm::max(high, point);
   }
   const glm::vec3 size = high - low;
   // the file is written, but objects the shader left out are missing from it: scripts must notice
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
   if (arguments.json_output)
   {
      std::cout << json{{"path", arguments.out},
                        {"triangles", mesh.triangleCount()},
                        {"watertight", mesh.isWatertight()},
                        {"volume_mm3", mesh.volume()},
                        {"bounds_mm", {{low.x, low.y, low.z}, {high.x, high.y, high.z}}},
                        {"size_mm", {size.x, size.y, size.z}},
                        {"problems", loaded.problems}}
                       .dump(1)
                << "\n";
      return status;
   }
   printProblems(loaded.problems);
   std::printf(
      "%s: %zu triangles, %s\n", arguments.out.c_str(), mesh.triangleCount(), mesh.isWatertight() ? "watertight" : "not watertight"
   );
   std::printf("size: %.2f x %.2f x %.2f mm (X, Y, Z)\n", size.x, size.y, size.z);
   return status;
}

json regionsJson(const std::vector<printcheck::Region>& regions, bool thin)
{
   json result = json::array();
   for (const auto& region : regions)
   {
      json entry{
         {"area_mm2", region.area_mm2},
         {"centre_mm", {region.centre.x, region.centre.y, region.centre.z}},
         {"bounds_mm", {{region.low.x, region.low.y, region.low.z}, {region.high.x, region.high.y, region.high.z}}}
      };
      if (thin)
      {
         entry["thinnest_mm"] = region.thinnest_mm;
      }
      result.push_back(entry);
   }
   return result;
}

void printRegions(const char* heading, const std::vector<printcheck::Region>& regions, bool thin)
{
   constexpr std::size_t printed_regions = 10;
   std::printf("%s: %zu patches\n", heading, regions.size());
   for (std::size_t i = 0; i < std::min(regions.size(), printed_regions); ++i)
   {
      const auto& region = regions[i];
      std::printf("  %8.2f mm2 around (%.1f, %.1f, %.1f)", region.area_mm2, region.centre.x, region.centre.y, region.centre.z);
      if (thin)
      {
         std::printf(", thinnest %.2f mm", region.thinnest_mm);
      }
      std::printf("\n");
   }
}

/// samples the scene like export does and reports its overhangs and thin walls (core/printcheck.h)
int runPrintCheck(const Arguments& arguments, const NodeLibrary& library)
{
   constexpr float default_resolution = 0.2f;
   const float resolution = arguments.resolution_given ? arguments.resolution : default_resolution;
   if ((resolution < min_resolution_mm) || (resolution > max_resolution_mm) || (arguments.print_limits.min_wall_mm <= 0.0f))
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
   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const GeneratedScene code = generateSceneCode(loaded.scene, library, ParameterBinding::Baked);
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "the scene has no surface to check: %s\n", error.c_str());
      return exit_problems;
   }
   DistanceGrid grid = gridAround(*bounds, resolution);
   if (sampleCount(grid) > max_samples)
   {
      std::fprintf(stderr, "the grid would have %.0f million samples: use a coarser --resolution\n", sampleCount(grid) / 1.0e6);
      return exit_problems;
   }
   Mesh mesh;
   if (!sampler.mesh(code, grid, mesh, error))
   {
      std::fprintf(stderr, "could not sample the shape: %s\n", error.c_str());
      return exit_problems;
   }
   const auto report = printcheck::check(mesh, grid, arguments.print_limits);
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
   if (arguments.json_output)
   {
      std::cout << json{{"min_wall_mm", arguments.print_limits.min_wall_mm},
                        {"overhang_degrees", arguments.print_limits.overhang_degrees},
                        {"resolution_mm", resolution},
                        {"plate_z_mm", report.plate_z},
                        {"surface_area_mm2", report.surface_area_mm2},
                        {"overhang_area_mm2", report.overhang_area_mm2},
                        {"thin_wall_area_mm2", report.thin_area_mm2},
                        {"overhangs", regionsJson(report.overhangs, false)},
                        {"thin_walls", regionsJson(report.thin_walls, true)},
                        {"problems", loaded.problems}}
                       .dump(1)
                << "\n";
      return status;
   }
   printProblems(loaded.problems);
   std::printf(
      "surface %.1f mm2, build plate at Z %.2f mm, checked at %.2f mm resolution\n", report.surface_area_mm2, report.plate_z, resolution
   );
   std::printf("overhang beyond %.0f degrees: %.1f mm2\n", arguments.print_limits.overhang_degrees, report.overhang_area_mm2);
   printRegions("overhangs", report.overhangs, false);
   std::printf("walls thinner than %.2f mm: %.1f mm2 (both sides count)\n", arguments.print_limits.min_wall_mm, report.thin_area_mm2);
   printRegions("thin walls", report.thin_walls, true);
   return status;
}

/// export-asset: unwraps the retopology result, bakes its maps and writes a .glb or an OBJ with textures
int writeUnwrappedAsset(
   const Arguments& arguments,
   const Scene& scene,
   const NodeLibrary& library,
   const RetopologyResult& result,
   std::chrono::steady_clock::time_point started
)
{
   if (!(arguments.texture_size >= 64 && arguments.texture_size <= 16384))
   {
      std::fprintf(stderr, "--texture-size must be between 64 and 16384\n");
      return exit_usage;
   }
   const auto summary = exportTexturedAsset(scene, library, arguments.parts.front(), result, arguments.texture_size, arguments.out);
   if (!summary)
   {
      std::fprintf(stderr, "%s\n", summary.error().c_str());
      return exit_problems;
   }
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
   if (arguments.json_output)
   {
      std::cout << json{{"triangles", summary->triangles},
                        {"vertices", summary->vertices},
                        {"source_vertices", summary->source_vertices},
                        {"charts", summary->chart_count},
                        {"baked_texels", summary->baked_texels},
                        {"texture_size", arguments.texture_size},
                        {"seconds", seconds}}
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "%s: %zu triangles, %u UV charts, %zu vertices (%zu before seams), %.1f s\n",
         arguments.out.c_str(),
         summary->triangles,
         summary->chart_count,
         summary->vertices,
         summary->source_vertices,
         seconds
      );
   }
   return EXIT_SUCCESS;
}

/// runs the Retopology panel's reduction on one part or group and writes the polygons as OBJ
int runRetopologyCommand(const Arguments& arguments, const NodeLibrary& library)
{
   const auto asset_format = (arguments.command == "export-asset") && arguments.out.ends_with(".glb");
   if ((arguments.parts.size() != 1) || !(arguments.out.ends_with(".obj") || asset_format))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded || !loaded.problems.empty())
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   const int id = arguments.parts.front();
   auto options = arguments.retopology;
   options.cell_size = arguments.resolution;
   if (!loaded.scene.find(id) || !(options.cell_size >= 0.02f && options.cell_size <= 100.f) || !(options.deviation > 0) ||
       !(options.crease >= 5 && options.crease <= 120))
   {
      std::fprintf(stderr, "invalid part or retopology settings\n");
      return exit_usage;
   }
   OffscreenContext context;
   VolumeSampler sampler;
   std::string error;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto started = std::chrono::steady_clock::now();
   auto prepared = prepareRetopology(loaded.scene, library, id, options, sampler);
   if (!prepared)
   {
      std::fprintf(stderr, "%s\n", prepared.error().c_str());
      return exit_problems;
   }
   auto result = std::holds_alternative<RetopologyResult>(*prepared) ? std::move(std::get<RetopologyResult>(*prepared))
                                                                     : runRetopology(std::get<RetopologyJob>(std::move(*prepared)));
   if (!result)
   {
      std::fprintf(stderr, "%s\n", result.error().c_str());
      return exit_problems;
   }
   if (arguments.command == "export-asset")
   {
      return writeUnwrappedAsset(arguments, loaded.scene, library, *result, started);
   }
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
   std::ostringstream data;
   const auto mtl = std::filesystem::path(arguments.out).replace_extension(".mtl");
   data << "mtllib " << mtl.filename().string() << "\n";
   ObjWriter writer;
   std::vector<int> ids;
   auto append = [&](int part, PolygonMesh copy)
   {
      ids.push_back(part);
      return writer.append(data, copy, glm::mat4(1), part, loaded.scene.find(part)->name, true);
   };
   bool written = true;
   if (result->sampledFaces)
   {
      auto sampled = *result->mesh;
      sampled.positions.resize(result->sampledVertices);
      sampled.faces.resize(result->sampledFaces);
      written = append(id, std::move(sampled));
   }
   for (const auto& part : result->profiles)
   {
      written = written && append(part.first, part.second);
   }
   std::ofstream materials(mtl);
   writePartMaterials(materials, loaded.scene, library, ids);
   materials.close();
   std::ofstream file(arguments.out);
   file << data.str();
   file.close();
   if (!written || !materials || !file)
   {
      std::fprintf(stderr, "could not write %s\n", arguments.out.c_str());
      return exit_problems;
   }
   const auto triangles = result->mesh->faces.size() - result->quads;
   const auto runtime = triangles + 2 * result->quads;
   if (arguments.json_output)
   {
      std::cout << json{{"quads", result->quads},
                        {"triangles", triangles},
                        {"runtime_triangles", runtime},
                        {"budget", options.budget},
                        {"sampled_faces", result->sampledFaces},
                        {"profile_parts", result->profiles.size()},
                        {"profile_segments", result->segments},
                        {"constrained", result->constrained},
                        {"seconds", seconds}}
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "%s: %zu quads, %zu triangles, runtime %zu / %zu, %.1f s\n",
         arguments.out.c_str(),
         result->quads,
         triangles,
         runtime,
         options.budget,
         seconds
      );
   }
   return EXIT_SUCCESS;
}
}  // namespace

int main(int argc, char** argv)
{
   const auto arguments = parseArguments(argc, argv);
   const auto needs_scene =
      arguments && ((arguments->command == "render") || (arguments->command == "export") || (arguments->command == "validate") ||
                    (arguments->command == "sculpt") || (arguments->command == "auto-skeleton") || (arguments->command == "key") ||
                    (arguments->command == "shadertoy") || (arguments->command == "retopology") || (arguments->command == "export-asset") ||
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
      if (arguments->scene.empty() || arguments->parts.empty() || !arguments->out.ends_with(".obj"))
      {
         std::cerr << usage_text;
         return exit_usage;
      }
      auto loaded = loadAndCheck(arguments->scene, library);
      if (!loaded.loaded || !loaded.problems.empty())
      {
         printProblems(loaded.problems);
         return exit_problems;
      }
      std::ostringstream data;
      auto mtl = std::filesystem::path(arguments->out).replace_extension(".mtl");
      auto count = arguments->command == "sdf-obj" ? sampleParts(data, loaded.scene, library, *arguments, mtl.filename().string())
                                                   : writeRevolvedParts(data, loaded.scene, arguments->parts, 48, mtl.filename().string());
      if (!count)
      {
         std::cerr << count.error() << "\n";
         return exit_problems;
      }
      std::ofstream materials(mtl);
      writePartMaterials(materials, loaded.scene, library, arguments->parts);
      materials.close();
      if (!materials)
      {
         std::cerr << "Could not write MTL\n";
         return exit_problems;
      }
      std::ofstream file(arguments->out);
      file << data.str();
      file.close();
      if (!file)
      {
         std::cerr << "Could not write OBJ\n";
         return exit_problems;
      }
      std::cout << *count << " quads\n";
      return EXIT_SUCCESS;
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
