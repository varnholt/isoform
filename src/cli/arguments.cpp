#include "cli/arguments.h"

#include "cli/animationcommands.h"
#include "cli/pointtext.h"
#include "core/colortext.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/printcheck.h"
#include "core/sculpt.h"
#include "core/sculptpaint.h"
#include "gpu/glversion.h"
#include "gpu/retopologyrun.h"
#include "gpu/scenebounds.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <glm/common.hpp>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
constexpr int max_turntable_frames = 720;

constexpr float max_pitch_degrees = 90.0f;  // straight up or down has no "up" in the image
}  // namespace

const char* const usage_text = R"(usage:
  isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--checker] [--checker-size <mm>] [--exact] [--matcap <name>] [--matcap-tint] [--print-check] [--time <s>] [--turntable <frames>]
      [--yaw <deg>] [--pitch <deg>] [--frame x,y,z,x,y,z] [--json]
    --checker draws the surface checker instead of the shaded scene: squares of --checker-size mm (default: one that
    suits the model) laid out by each shape's surface coordinates, red where they are stretched, blue where squeezed,
    seams as yellow lines, a green dot where a part's rows start, dark grey where a shape gives no coordinates.
  isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--format stl|<plugin format>] [--plugins <folder>] [--json]
  isoform_cli print-check <scene> [--min-wall 0.8] [--overhang 45] [--resolution 0.2] [--json]
    Reports what a 3D printer would struggle with: overhangs (surfaces facing down more than --overhang degrees from
    the vertical, away from the build plate at the model's lowest point) and walls thinner than --min-wall mm, each as
    patches with area, centre and box. render --print-check colours the same in the images (red overhang, blue thin).
  isoform_cli sdf-obj <scene> --part <id> [--part <id> ...] --out <file.obj> [--resolution 0.5]
  isoform_cli profile-obj <scene> --part <id> [--part <id> ...] --out <file.obj>
    Writes profile parts as quad meshes; revolve-obj is its older name and does the same.
  isoform_cli sculpt <scene> --part <id> --out <scene> [--resolution <mm>] [--json]
      [--brush standard|clay|inflate|smooth|move|flatten|pinch|dam] [--radius <mm>] [--strength 0..1]
      [--falloff smooth|sharp|flat|linear] [--invert] [--symmetry xyz] [--stroke x,y,z;x,y,z;...] [--drag x,y,z]
      [--layer <name>|base] [--layer-strength <-1..2>] [--layer-visible 0|1] [--merge-layer]
      [--mask-stroke x,y,z;...] [--mask invert|clear|blur|cavity|edges|facing:x,y,z]
      [--color <colour>] [--paint-stroke x,y,z;...] [--paint fill|clear]
    Converts the part to a sculpt object (unless it is one), then sculpts it: options apply to the strokes after them,
    --stroke points are world positions near the surface, --drag moves the surface at the stroke's first point
    (Move brush). --resolution is the cell size of a new conversion.
    --layer sends the strokes after it into a sculpt layer (made when missing; "base" for none); --layer-strength,
    --layer-visible and --merge-layer (into the base) act on that layer. A stroke shows its layer at strength 1 again.
    --mask-stroke paints a mask along the points (with --invert: erases it); masked parts are protected from the strokes
    after it. --mask changes the whole mask; facing masks the surface facing the world direction x,y,z.
    --paint-stroke paints --color (default white) along the points (with --invert: wipes it off); --paint
    fill paints the whole surface, clear removes the paint. Masked parts keep their paint.
  isoform_cli parts [<words> ...] [--group <name>] [--json]
    Lists the ready-made parts (screws, nuts, ...) that fit every word: in the name, the tags or the group, or a size
    such as M6. Without words it lists them all.
  isoform_cli add-part [<scene>] --type <part> --out <scene> [--set <parameter>=<value> ...] [--at x,y,z]
      [--rotation x,y,z] [--from x,y,z --to x,y,z] [--name <name>] [--after <id>] [--on <id>] [--json]
    Adds a ready-made part. A value is a number, on, off or a choice, e.g. --set size=M6 --set shaft_length=16. Outline
    cuts take --set "points=x,y[,rounding];..." with rounding -1 smooth, 0 or left out sharp, r > 0 rounded. Screws
    have their pivot where the head seats and point down. Holes
    cut every shape above them in the same group: --after <id> puts a part right after that object, so what follows
    stays whole. Patterns (knurls, holes, ribs, ...) are relief for a shape: --on <id> names it, and strength=<mm> sets
    how far they stand out (negative: cut in); without --on they come on a sample. A rope or
    chain goes --from one point --to another instead of --at and --rotation: the rope gets the length for it, the chain the
    number of whole links that comes closest; with --set curve=<degrees> it hangs down between them. Without <scene> it starts from an empty scene.
  isoform_cli save-part <scene> --part <id> [--part <id> ...] [--name <name>] [--json]
    Saves objects of a scene as one of your own parts: a copy with modifiers, materials, paint and sculpts. The Parts
    panel, parts and add-part offer it from the next start on. Several objects become a group. Scenes that use the part
    hold a copy of it, so they do not need it. It takes the name of the first object when --name is left out.
  isoform_cli shadowbox [<scene>] --out <scene> [--front <points>] [--side <points>] [--top <points>] [--at x,y,z] [--json]
    Adds a ShadowBox: the shape whose front, side and top silhouettes are the given outlines (the intersection of
    three extruded Outline shapes, in a group). Points are "a,b[,rounding];..." with rounding -1 smooth, 0 (or left
    out) a sharp corner, r > 0 a rounded corner. --front is (x, z), --side (y, z), --top (x, y), all world mm.
    Silhouettes left out keep the default dome. Without <scene> it starts from an empty scene.
  isoform_cli auto-skeleton <scene> --part <id> --out <scene> [--resolution <mm>] [--max-balls <n>] [--json]
    Fits a Skeleton shape (balls joined by tapered links) to the part, so it can be posed: puts it right after the
    part and hides the part. --resolution is the sampling cell size (default as for sculpt), --max-balls at most 128.
  isoform_cli surface-map <scene> --part <id> [--out <scene>] [--mode from_shape|planar|box|cylinder|sphere|along_curve|
      along_skeleton_limb|box_by_surface] [--tile u,v] [--offset u,v] [--rotation <deg>] [--fit] [--gizmo-position x,y,z]
      [--gizmo-rotation x,y,z] [--gizmo-size x,y,z] [--bend <deg>] [--fix-part <n> [--from-other-end on|off]
      [--reversed on|off] [--seam-turn <deg>]] [--start-at x,y,z] [--seam-at x,y,z] [--clear-fixes]
      [--probe x,y,z;...] [--json]
    Sets how patterns that follow the surface (Crochet, the checker, exported texture coordinates) lie on the part, like
    3ds Max's UVW Map: adds a Surface Map modifier on top of its stack when it has none, its gizmo around the part.
    --tile repeats the pattern across the gizmo (or round and along each part), --offset moves it by a share of a
    repeat, --rotation turns it about the mapping's axis (moves the seam), --fit puts the gizmo around the part again.
    --gizmo-position (mm) and --gizmo-rotation (degrees, X then Y then Z) place the gizmo in the part's space,
    --gizmo-size sets its size in mm, --bend how far along_curve bends its axis over the gizmo's height.
    Fixes on the surface, per part (the checker shows part numbers' seams and row starts): --fix-part <n> picks a part,
    --from-other-end on|off starts its rows at its other end, --reversed on|off sends them round the other way,
    --seam-turn <deg> turns its seam round the part; --clear-fixes drops all fixes. Like the Fix surface tool's
    gestures, --start-at starts the rows of the surface part under a point (world mm, on or near the part) at the end
    nearest it, and --seam-at turns that part's seam onto the point. --probe lists the surface coordinates at points:
    the surface part, mm along it from its row start, its length, the share round it from its seam and the row's
    length. Without --out nothing is changed and the map, its fixes and the probed points are only listed.
  isoform_cli decal <scene> --part <id> [--image <file>] --out <scene> [--layer <n> [--remove]] [--surface-part <n>]
      [--width <mm>] [--at u,v] [--angle <deg>] [--opacity 0..1] [--repeat on|off]
      [--projection surface|triplanar|front|side|top] [--json]
    Puts a picture on the part like a sticker: a new material layer on top whose image (PNG, JPEG or BMP, embedded in
    the scene) is laid out by the part's surface coordinates, without repeating. The layer keeps the look of the part's
    base layer, so the decal shares its gloss. --surface-part puts it on one part of the surface only (Box map: 0 +X
    side, 1 -X, 2 +Y, 3 -Y, 4 top, 5 bottom; Skeleton: one limb); --at is mm across and up from the part's middle.
    Shapes written as code give no coordinates: add a Surface Map first (surface-map --mode box).
    --layer changes the image of that material layer instead (only the options given; --image swaps the picture),
    --remove takes it off: a layer above the base goes with it. --projection triplanar, front (XZ), side (YZ) or top
    (XY) lays the image out in space instead of by the surface, as the editor's image texture does; --repeat on tiles it.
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
  isoform_cli drop <scene> --part <id> [--part <id> ...] [--out <scene>] [--sink <mm>] [--json]
    Lets each part fall straight down until it touches what lies below it (or lifts it out of what it sits in), with its
    real shape, turned and modified as it is. A group falls as one; parts of a stack stay on each other. Without anything
    below, the floor at z = 0 holds it. --sink presses the parts that far into the ground. Without --out it changes the
    scene file.
  isoform_cli scatter <scene> --part <id> [--part <id> ...] --on <id> [--out <scene>] [--count 30] [--density <n>]
      [--min-size 0.7] [--max-size 1.3] [--turn 360] [--tilt 0] [--follow-slope on|off] [--max-slope 50] [--spacing 0]
      [--sink 0] [--avoid-others on|off] [--patches 0] [--patch-size 100] [--seed 1] [--field on|off]
      [--area whole|rectangle|circle] [--area-center x,y] [--area-size width,depth] [--soft-edge 0]
      [--brightness-variation 0] [--hue-variation 0] [--disorder 0.85] [--ground-points 33] [--json]
    Spreads copies of the parts over the upper side of part --on, each touching the ground: --count copies (at most 500)
    or --density per 100 x 100 mm, sized between --min-size and --max-size times the original, turned by up to --turn
    and leaning by up to --tilt degrees. They lie with the slope and leave ground steeper than --max-slope degrees,
    places where other objects stand and --spacing mm between copies free. --sink presses them into the ground (mm, for
    a full-size copy). --patches 0 to 1 gathers them in loose patches about --patch-size mm wide: 0 spreads them evenly,
    1 leaves the ground bare between the patches. The same --seed gives the same arrangement.
    The copies are ordinary parts in a new group.
    --area keeps them in a rectangle or circle, thinning out over the last --soft-edge mm. --brightness-variation 0.2
    makes each copy up to 20 percent brighter or darker, --hue-variation 10 turns its colours by up to 10 degrees.
    --field on makes one field by formula instead: any number of copies, cheap to draw and small when exported, but none
    can be moved on its own and --spacing does not apply. --disorder 0 puts them in rows, 1 anywhere. A field lies on the
    ground as measured at --ground-points places along each side of the area; scatter again after changing the ground.
  isoform_cli retopology <scene> --part <id> --out <file.obj> [--method fast|shape|adaptive|quads] [--resolution 0.5]
      [--budget 8000] [--tolerance 1] [--segments 0] [--error 0.25] [--crease 40] [--passes 2] [--merged] [--weld]
      [--combine-materials] [--recipe] [--json]
    Runs the Retopology panel on a part or group and writes its polygons. With --method quads (the default) every
    object of a group gets its own mesh, an OBJ object named like the scene object; shapes blended into each other
    stay one mesh. --merged writes one merged skin instead. --weld joins overlapping objects into one mesh with a
    strip of quads along each seam; --combine-materials joins objects that share a material (fewer draw calls).
    The objects share --budget runtime triangles (default 8000) by surface area. With --tolerance and no --budget, or
    --budget 0, each object instead gets as many quads as keep it within --tolerance percent of its size of its
    surface (flat parts few, round parts more); turned parts become rings and repeated parts identical copies.
    --resolution is the cell size. --crease is the angle in degrees from which an edge stays sharp, --passes how often
    the faces are evened out. --recipe is an experiment: it joins the shapes' exact meshes where it can.
    The older methods reduce the sampled triangles and make one mesh: fast, shape (round parts keep their rings) and
    adaptive (--error is how far its surface may move, in mm). An option that does not fit the method is refused.
    --segments fixes the segment count of round profile parts (8 to 96); 0, the default, picks it from each part's size.
  isoform_cli export-asset <scene> --part <id> --out <file.glb|file.obj> [retopology options] [--texture-size 1024] [--json]
    Retopologizes the part like the retopology command, unwraps it into non-overlapping UV charts and bakes
    --texture-size maps from the part's field: colour (with sculpt paint), normal, occlusion / roughness / metallic
    and curvature. .glb writes one glTF file with the maps inside (curvature beside it as <name>_curvature.png),
    .obj writes OBJ, MTL and the maps as PNG files. Each object is its own glTF node or OBJ object, and all of them
    share one texture sheet; --merged writes one mesh.
      [--auto-unwrap] [--padding 4] [--mirror-uvs] [--uv-layout <file.png>]
    --auto-unwrap lays the texture out with one chart per part (Skeleton limbs, body, head, each primitive), seams
    where they are least seen, charts relaxed and packed with one texel density; prints the fill and each chart's
    stretch (1.00 is none). --padding keeps that many pixels around each chart; --mirror-uvs lets a part mirrored
    across X = 0 share its twin's texels; --uv-layout writes the charts coloured by stretch as a PNG. When triangles
    lie mirrored or overlap in the texture, or a chart is stretched more than 3 times, it warns and exits with 1.
  isoform_cli nodes [--json]
  isoform_cli plugins [--plugins <folder>] [--json]
    Lists the compiled plugins (default: the plugins folder next to the program) and the export formats they add.
  isoform_cli validate <scene|node.glsl> [--json]
    Checks a scene, or a node file of your own: its header lines, its functions and whether its GLSL compiles. The
    folder the file is in (primitives, materials, ...) tells its kind. Every command also reads the nodes folder next
    to the program, as the editor does.
  isoform_cli key <scene> --out <scene> [--part <id> --target <value> --key <time>:<value> [--key ...]]
      [--interpolation linear|smooth|step] [--clear] [--duration <s>] [--loop on|off] [--time-of-day h:m:s] [--json]
    Sets animation keys. Targets: position, rotation, scale, turn (degrees about the part's own axis), shape.<parameter>, operation.<parameter>,
    modifier.<index>.<parameter> (0 is the bottom of the stack), material.<layer>.<parameter>, material.<layer>.amount,
    material.<layer>.mask.<parameter>, light.color, light.intensity, light.range, light.hotspot, light.falloff (spot
    angles in degrees), light.softness, pose.<ball> (a Skeleton ball's rotation, which turns the balls hanging from it). A value is one number or x,y,z, e.g. --key 0:0,0,0 --key 2:0,0,40; a colour may be --key 1:#ff8800. --clear removes
    the part's keys first (only the target's when one is given).
  isoform_cli drive <scene> --part <id> --by <id> [--as mesh|axle|escapement|swing] [--swing <deg>] [--angle <deg>] [--offset <mm>] [--flip] [--out <scene>]
      [--json]; or drive <scene> --part <id> --clock <seconds per turn> [--ticks <per second>] [--flip]; or ... --free
    Lets one object turn another. mesh puts a gear's teeth into the driver's teeth: right distance, same module, ratio by
    the tooth counts, --angle round the driver. axle fixes anything (a gear, a hand, a group) to the driver's axle;
    --angle is where it points while the first wheel is at turn 0. The
    relation stays in the scene, so changing a tooth count moves and turns the whole train. Without --angle or --offset
    the part goes to the nearest place from where it stands. Animate it with key --target turn on the first wheel.
    escapement sets an escape_anchor on an escape_wheel: the wheel and its whole train then run in ticks. swing makes a
    balance_wheel or anything else swing with the ticks of an anchor, --swing degrees to each side, where it stands.
    --clock lets the time of day turn the part, as it is modelled at midnight: 43200 for an hour hand, 3600 for a minute
    hand, 60 for a seconds hand. The Shadertoy export then shows the viewer's time, pictures the time set with
    key --time-of-day or render --time-of-day h:m:s (or now).
  isoform_cli wear <scene> --part <id> [--part <id> ...] --kind <kind> [--out <scene>] [--amount <0..1>] [--size <mm>]
      [--unevenness <0..1>] [--seed <n>] [--json]
    Puts wear or dirt on parts as normal material layers that can be edited like any other: worn edges, scratches, dirt in
    hollows, streaks, dust, sand, snow, or a ready-made set of them. wear --kind list names the kinds. Values left out suit
    the part's size.
  isoform_cli sky <scene> [--out <scene>] [--sky on|off] [--sun turn,height] [--sky-brightness <n>] [--sky-haze <0..1>]
      [--clouds <0..1>] [--cloud-variation <0..20>] [--cloud-direction <deg>] [--cloud-stretch <0..1>]
      [--horizon-clouds <0..1>] [--sky-blue <0..1>] [--horizon-blue <0..1>] [--json]
    Gives the scene a sky with a sun that lights it, in the live view and in path traced pictures, or changes the one it
    has. turn is where the sun stands (0 towards +X, 90 towards +Y), height is above the horizon, both in degrees: 5 is a
    sunset, 60 noon. Every cloud variation gives other clouds. Stretch 0 is heaped clouds, 1 long flat bands, which run in
    the cloud direction (0 along X, 90 along Y); the direction turns all clouds. Horizon clouds are a bank low over the
    horizon, apart from the clouds above. Sky blue makes the blue deeper; horizon blue keeps the sky blue down to the
    horizon, where it is pale otherwise. Without --out it changes the scene file. render takes the same options for one
    picture.
  isoform_cli water <scene> [--out <scene>] [--water on|off] [--water-level <mm>] [--waves height,length[,direction]]
      [--water-color <colour>] [--clear-depth <mm>] [--foam <mm>] [--splash <mm>]
      [--wave-stretch <amount>[,direction]] [--breaker distance,height[,gaps[,lines]]] [--deep-color <colour>]
      [--deep-depth <mm>] [--json]
    Fills the scene with water up to a level, or changes the water it has. The ground and everything else below the level
    show through it. Something white takes on the water's colour after --clear-depth mm. Foam reaches --foam mm from
    whatever the water touches; things are wet up to --splash mm above the waves. The direction is where the waves run
    (0 towards +X, 90 towards +Y). --wave-stretch 4,0 makes the waves four times longer along X, for flat swell.
    --breaker 1500,40,0.4,2 lets waves 40 mm high break in 2 white lines that follow the shore, the first 1500 mm out,
    with gaps from 0 (none) to 1 (hardly any wave left); height 0 takes them away. --deep-color takes over with depth,
    fully from --deep-depth mm on; 0 keeps one colour. Without --out it changes the scene file. render takes the same
    options.
  isoform_cli place-camera <scene> --part <id> [--out <scene>] [--crossing lower-left|lower-right|upper-left|upper-right]
      [--horizon upper|lower|keep] [--camera <eight numbers>] [--json]
    Turns and moves the scene's camera so the part's middle sits on that crossing of the golden ratio lines and the
    horizon on the upper (default) or lower line; keep leaves the camera as steep as it was. No object moves, and the
    part is seen from the same side and distance. It starts from the scene's camera, or from --camera, or without
    either from a view that frames the part. Prints the camera as render --camera takes it and stores it in the scene,
    where path traced pictures use it.
  isoform_cli undo <scene> [--steps 1] [--list] [--json]
    Takes back the last change (or the last --steps changes) a command made to the scene file. Every command that
    overwrites a scene first keeps the old file in the .isoform-history folder next to it (the last 10 versions); undo
    puts one back and keeps the replaced file there as <name>.undone. --list only lists the earlier versions.
  isoform_cli shadertoy <scene> --out <file.glsl> [--camera-target x,y,z] [--camera-distance <mm>] [--yaw <deg>] [--pitch <deg>]
      [--path-trace]
    Writes a Shadertoy image tab. An animated scene plays with iTime, and what follows the clock shows the viewer's time.
    Without camera options it looks through the scene's picture camera, if it has one. --path-trace follows light as the
    high quality pictures do, so the picture gets cleaner while it runs: --out gets the code of the Buffer A tab, and
    <name>_image.glsl beside it that of the Image tab. Both tabs read Buffer A on iChannel0. Not for scenes with water.
render takes --time <s> to show an animated scene at that time, and --turntable <frames> to draw one turn around the
model in that many frames instead of the views (<scene>_turntable_000.png, ...), from the height of the three-quarter
view and with one camera, so the model keeps its size: for a turntable video.
--yaw turns the three-quarter view (and the turntable's start) about the vertical axis, --pitch sets its height above
the horizon. --frame frames that box (min and max corner, mm) instead of the model and keeps the camera as it is: give
the same box to every --time of an animation and the clip's camera stands still.
Scenes are Isoform scene files (JSON). Z is up, lengths are millimetres, angles degrees.
Colours (sculpt --color, colour keys, colours in a scene file) may be sRGB as in a colour picker: "#ff8800", or
"srgb:255,136,0" (0..255, or 0..1 when no number is above 1). Plain numbers "0.6,0.25,0.03" (or "linear:...") are
linear RGB 0..1, as scene files store them: the same numbers look much lighter than in a colour picker. In a scene file
write "color": "#ff8800" or {"srgb": [255, 136, 0]}; a list of numbers stays linear. validate --json lists every colour
with its hex.
--matcap colours every surface from a MatCap image instead of lights and materials (clay_red, white_clay,
grey_skin, dark_wax, chrome, toon); --matcap-tint tints it with each surface's material colour.
Each view is framed tightly to the model; --size is the longer image side, the other follows the model's shape.
--path-trace <passes> follows light from surface to surface for a high quality picture; 256 passes are a good start,
more remove grain. Until it is finished there is only a picture named ..._live_preview.png.
Glowing materials light the scene. --exposure brightens (above 1) or darkens it,
--vignette 0.25 darkens the corners, --haze r,g,b,thickness fills the air (thickness per metre, about 0.01).
--denoise on removes most of the grain once the passes are done, so 16 to 64 passes make a usable draft; it needs at
least 8. Fine detail that the few passes have not shown yet may come out soft; with more passes it changes less and less.
--film frames,fps writes numbered pictures from --time on through the camera of the scene's timeline. Without --camera,
pictures of a scene with such a camera are taken through it. The next options replace what the scene file says:
--lens radius,distance blurs what is not at that distance (mm). --shutter <seconds> blurs what the timeline moves.
--flare x,y,z,r,g,b,strength adds the glare of a bright light there; may be given up to 8 times.
--camera eyex,y,z,targetx,y,z,angle,roll takes a 16:9 picture from that point (mm, horizontal angle of view in degrees).
--guides golden,thirds,spiral draws lines that help to compose a picture on a copy of it, <scene>_<view>_guides.png:
golden ratio lines, thirds and golden spirals; spiral-lower-left, -lower-right, -upper-left and -upper-right draw one
turn only. --size-reference bar|hand draws a 1 m ruler (10 cm or 10 m when that suits the picture better) or an adult's
hand there, as large as it would look beside the part given with --part, or else where the camera looks.
--exact skips the stored distances; it is a check for tests and comparisons, the pictures look the same.
--gl 41 (any command) renders with OpenGL 4.1 core, as on macOS, to check the portable shader path.
)";

std::optional<float>* SkyRequest::number(std::string_view option)
{
   const std::pair<std::string_view, std::optional<float>*> options[] = {
      {"--sky-brightness", &brightness},
      {"--sky-haze", &haze},
      {"--clouds", &clouds},
      {"--cloud-variation", &cloud_variation},
      {"--cloud-direction", &cloud_direction},
      {"--cloud-stretch", &cloud_stretch},
      {"--horizon-clouds", &horizon_clouds},
      {"--sky-blue", &blue},
      {"--horizon-blue", &horizon_blue}
   };
   const auto* const found = std::ranges::find(options, option, [](const auto& entry) { return entry.first; });
   return (found != std::end(options)) ? found->second : nullptr;
}

void SkyRequest::applyTo(Sky& sky) const
{
   const bool changed = !sun.empty() || brightness || haze || clouds || cloud_variation || cloud_direction || cloud_stretch ||
                        horizon_clouds || blue || horizon_blue;
   sky.enabled = enabled.value_or(sky.enabled || changed);
   if (!sun.empty())
   {
      sky.sun_turn_degrees = sun[0];
      sky.sun_height_degrees = sun[1];
   }
   sky.brightness = brightness.value_or(sky.brightness);
   sky.haze = haze.value_or(sky.haze);
   sky.clouds = clouds.value_or(sky.clouds);
   sky.cloud_variation = cloud_variation.value_or(sky.cloud_variation);
   sky.cloud_direction_degrees = cloud_direction.value_or(sky.cloud_direction_degrees);
   sky.cloud_stretch = cloud_stretch.value_or(sky.cloud_stretch);
   sky.horizon_clouds = horizon_clouds.value_or(sky.horizon_clouds);
   sky.blue = blue.value_or(sky.blue);
   sky.horizon_blue = horizon_blue.value_or(sky.horizon_blue);
   sky::clamp(sky);
}

void WaterRequest::applyTo(Water& water) const
{
   const bool changed =
      level || !waves.empty() || color || clear_depth || foam || splash || !stretch.empty() || !breaker.empty() || deep_color || deep_depth;
   water.enabled = enabled.value_or(water.enabled || changed);
   water.level = level.value_or(water.level);
   if (!waves.empty())
   {
      water.wave_height = waves[0];
      water.wave_length = waves[1];
      water.wave_turn_degrees = (waves.size() > 2) ? waves[2] : water.wave_turn_degrees;
   }
   water.color = color.value_or(water.color);
   water.clear_depth = clear_depth.value_or(water.clear_depth);
   water.foam = foam.value_or(water.foam);
   water.splash = splash.value_or(water.splash);
   if (!stretch.empty())
   {
      water.wave_stretch = stretch[0];
      water.stretch_turn_degrees = (stretch.size() > 1) ? stretch[1] : water.stretch_turn_degrees;
   }
   if (!breaker.empty())
   {
      water.breaker_distance = breaker[0];
      water.breaker_height = breaker[1];
      water.breaker_gaps = (breaker.size() > 2) ? breaker[2] : water.breaker_gaps;
      water.breaker_lines = (breaker.size() > 3) ? static_cast<int>(std::lround(breaker[3])) : water.breaker_lines;
   }
   water.deep_color = deep_color.value_or(water.deep_color);
   water.deep_depth = deep_depth.value_or(water.deep_depth);
   water::clamp(water);
}

ShotCamera shotCameraFrom(const std::vector<float>& numbers)
{
   return {{numbers.at(0), numbers.at(1), numbers.at(2)}, {numbers.at(3), numbers.at(4), numbers.at(5)}, numbers.at(6), numbers.at(7)};
}

std::optional<Arguments> parseArguments(int argc, char** argv)
{
   if (argc < 2)
   {
      return std::nullopt;
   }
   Arguments arguments;
   arguments.command = argv[1];
   const bool sky_options = (arguments.command == "sky") || (arguments.command == "render");
   const bool retopology_options = (arguments.command == "retopology") || (arguments.command == "export-asset");
   const bool water_options = (arguments.command == "water") || (arguments.command == "render");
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
                arguments.command == "retopology" || arguments.command == "export-asset" || arguments.command == "repeat-along" ||
                arguments.command == "drop" || arguments.command == "scatter" || arguments.command == "surface-map" ||
                arguments.command == "decal" || arguments.command == "place-camera" || arguments.command == "render" ||
                arguments.command == "drive" || arguments.command == "wear" || arguments.command == "save-part") &&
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
      else if ((argument == "--size") && (arguments.command != "wear") && has_value)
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
      else if ((arguments.command == "export-asset") && (argument == "--auto-unwrap"))
      {
         arguments.auto_unwrap.enabled = true;
      }
      else if ((arguments.command == "export-asset") && (argument == "--mirror-uvs"))
      {
         arguments.auto_unwrap.share_mirrored = true;
      }
      else if ((arguments.command == "export-asset") && (argument == "--padding") && has_value)
      {
         arguments.auto_unwrap.padding = std::atoi(argv[++i]);
      }
      else if ((arguments.command == "export-asset") && (argument == "--uv-layout") && has_value)
      {
         arguments.auto_unwrap.layout_image = argv[++i];
      }
      else if (retopology_options && has_value &&
               ((argument == "--method") || (argument == "--budget") || (argument == "--segments") || (argument == "--error") ||
                (argument == "--crease") || (argument == "--passes") || (argument == "--tolerance")))
      {
         const std::string value = argv[++i];
         auto& options = arguments.retopology;
         arguments.retopology_given.push_back(argument);
         if (argument == "--method")
         {
            static constexpr std::array<std::pair<const char*, RetopologyMethod>, 4> methods = {
               {{"fast", RetopologyMethod::Fast},
                {"shape", RetopologyMethod::ShapeAware},
                {"adaptive", RetopologyMethod::Adaptive},
                {"quads", RetopologyMethod::QuadRemesh}}
            };
            const auto found = std::ranges::find(methods, value, &std::pair<const char*, RetopologyMethod>::first);
            if (found == methods.end())
            {
               if (value == "quadflow")
               {
                  std::fprintf(stderr, "--method quadflow was removed; use --method quads instead\n");
               }
               return std::nullopt;
            }
            options.method = found->second;
         }
         else if (argument == "--budget")
         {
            options.budget = static_cast<size_t>(std::max(0, std::atoi(value.c_str())));
         }
         else if (argument == "--tolerance")
         {
            options.tolerance = std::clamp(std::strtof(value.c_str(), nullptr), 0.05f, 10.f);
         }
         else if (argument == "--segments")
         {
            const int segments = std::atoi(value.c_str());
            options.segments = segments > 0 ? std::clamp(segments / 8 * 8, 8, 96) : 0;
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
      else if (retopology_options && (argument == "--pieces"))
      {
         arguments.retopology_given.push_back(argument);
         arguments.retopology.separate_pieces = true;  // the default now; kept so older scripts still run
      }
      else if (retopology_options && (argument == "--merged"))
      {
         arguments.retopology_given.push_back(argument);
         arguments.retopology.separate_pieces = false;
      }
      else if (retopology_options && (argument == "--combine-materials"))
      {
         arguments.retopology_given.push_back(argument);
         arguments.retopology.combine_materials = true;
      }
      else if (retopology_options && (argument == "--weld"))
      {
         arguments.retopology_given.push_back(argument);
         arguments.retopology.weld_pieces = true;
      }
      else if (retopology_options && (argument == "--recipe"))
      {
         arguments.retopology_given.push_back(argument);
         arguments.retopology.recipe = true;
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
      else if ((arguments.command == "decal") && (argument == "--remove"))
      {
         arguments.decal.remove = true;
      }
      else if ((arguments.command == "decal") && has_value &&
               ((argument == "--image") || (argument == "--surface-part") || (argument == "--width") || (argument == "--angle") ||
                (argument == "--opacity") || (argument == "--layer")))
      {
         const std::string value = argv[++i];
         DecalRequest& decal = arguments.decal;
         if (argument == "--image")
         {
            decal.image = value;
         }
         else if (argument == "--surface-part")
         {
            decal.surface_part = std::max(std::atoi(value.c_str()), -1);
         }
         else if (argument == "--layer")
         {
            decal.layer = std::max(std::atoi(value.c_str()), 0);
         }
         else
         {
            const float number = std::strtof(value.c_str(), nullptr);
            ((argument == "--width") ? decal.width : (argument == "--angle") ? decal.angle_degrees : decal.opacity) = number;
         }
      }
      else if ((arguments.command == "decal") && has_value && (argument == "--repeat"))
      {
         const std::string value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         arguments.decal.repeat = (value == "on");
      }
      else if ((arguments.command == "decal") && has_value && (argument == "--projection"))
      {
         const std::string value = argv[++i];
         const auto found = std::find(image_projection_names.begin(), image_projection_names.end(), value);
         if (found == image_projection_names.end())
         {
            return std::nullopt;
         }
         arguments.decal.projection = static_cast<int>(found - image_projection_names.begin());
      }
      else if ((arguments.command == "decal") && has_value && (argument == "--at"))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 2))
         {
            return std::nullopt;
         }
         arguments.decal.at = glm::vec2((*numbers)[0], (*numbers)[1]);
      }
      else if ((arguments.command == "surface-map") && has_value &&
               ((argument == "--gizmo-position") || (argument == "--gizmo-rotation") || (argument == "--gizmo-size") ||
                (argument == "--start-at") || (argument == "--seam-at")))
      {
         const auto point = parsePoint(argv[++i]);
         if (!point)
         {
            return std::nullopt;
         }
         SurfaceMapRequest& map = arguments.surface_map;
         auto& target = (argument == "--gizmo-position")   ? map.gizmo_position
                        : (argument == "--gizmo-rotation") ? map.gizmo_rotation
                        : (argument == "--gizmo-size")     ? map.gizmo_size
                        : (argument == "--start-at")       ? map.start_at
                                                           : map.seam_at;
         target = *point;
      }
      else if ((arguments.command == "surface-map") && has_value && (argument == "--bend"))
      {
         arguments.surface_map.bend_degrees = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "surface-map") && has_value && (argument == "--probe"))
      {
         auto points = parsePointList(argv[++i]);
         if (!points || points->empty())
         {
            return std::nullopt;
         }
         arguments.surface_map.probe = std::move(*points);
      }
      else if ((arguments.command == "surface-map") && (argument == "--fit"))
      {
         arguments.surface_map.fit = true;
      }
      else if ((arguments.command == "surface-map") && (argument == "--clear-fixes"))
      {
         arguments.surface_map.clear_fixes = true;
      }
      else if ((arguments.command == "surface-map") && has_value && ((argument == "--fix-part") || (argument == "--seam-turn")))
      {
         const std::string value = argv[++i];
         if (argument == "--fix-part")
         {
            arguments.surface_map.fix_part = std::max(std::atoi(value.c_str()), 0);
         }
         else
         {
            arguments.surface_map.seam_turn_degrees = std::strtof(value.c_str(), nullptr);
         }
      }
      else if ((arguments.command == "surface-map") && has_value && ((argument == "--from-other-end") || (argument == "--reversed")))
      {
         const std::string value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         ((argument == "--from-other-end") ? arguments.surface_map.from_other_end : arguments.surface_map.reversed) = (value == "on");
      }
      else if ((arguments.command == "surface-map") && has_value && ((argument == "--mode") || (argument == "--rotation")))
      {
         const std::string value = argv[++i];
         if (argument == "--mode")
         {
            arguments.surface_map.mode = value;
         }
         else
         {
            arguments.surface_map.rotation_degrees = std::strtof(value.c_str(), nullptr);
         }
      }
      else if ((arguments.command == "surface-map") && has_value && ((argument == "--tile") || (argument == "--offset")))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 2))
         {
            return std::nullopt;
         }
         ((argument == "--tile") ? arguments.surface_map.tile : arguments.surface_map.offset) = glm::vec2((*numbers)[0], (*numbers)[1]);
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
      else if (((arguments.command == "drop") || (arguments.command == "scatter")) && has_value &&
               arguments.place.readOption(argument, argv[i + 1]))
      {
         ++i;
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
      else if (argument == "--checker")
      {
         arguments.surface_check = true;
      }
      else if ((argument == "--checker-size") && has_value)
      {
         arguments.surface_check = true;
         arguments.surface_check_mm = std::strtof(argv[++i], nullptr);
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
      else if ((arguments.command == "shadertoy") && (argument == "--path-trace"))
      {
         arguments.path_traced_shadertoy = true;
      }
      else if ((argument == "--path-trace") && has_value)
      {
         arguments.path_trace_passes = std::atoi(argv[++i]);
      }
      else if ((argument == "--flare") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 7))
         {
            return std::nullopt;
         }
         arguments.flares.emplace_back(numbers->begin(), numbers->end());
      }
      else if ((argument == "--lens") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 2))
         {
            return std::nullopt;
         }
         arguments.lens.assign(numbers->begin(), numbers->end());
      }
      else if ((argument == "--film") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 2) || ((*numbers)[0] < 1.0f) || ((*numbers)[1] <= 0.0f))
         {
            return std::nullopt;
         }
         arguments.film_frames = static_cast<int>((*numbers)[0]);
         arguments.film_fps = (*numbers)[1];
      }
      else if ((arguments.command == "drive") && has_value && ((argument == "--by") || (argument == "--angle") || (argument == "--offset")))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 1))
         {
            return std::nullopt;
         }
         if (argument == "--by")
         {
            arguments.drive.by = static_cast<int>(numbers->front());
         }
         else
         {
            ((argument == "--angle") ? arguments.drive.angle_degrees : arguments.drive.offset) = numbers->front();
         }
      }
      else if ((arguments.command == "drive") && has_value &&
               ((argument == "--clock") || (argument == "--ticks") || (argument == "--swing")))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 1) || (numbers->front() < 0.0f))
         {
            return std::nullopt;
         }
         if (argument == "--clock")
         {
            arguments.drive.clock_seconds = numbers->front();
         }
         else if (argument == "--swing")
         {
            arguments.drive.swing_degrees = numbers->front();
         }
         else
         {
            arguments.drive.ticks_per_second = numbers->front();
         }
      }
      else if (((arguments.command == "key") || (arguments.command == "render")) && has_value && (argument == "--time-of-day"))
      {
         const auto seconds = timeOfDay(argv[++i]);
         if (!seconds)
         {
            return std::nullopt;
         }
         ((arguments.command == "key") ? arguments.key.time_of_day : arguments.time_of_day) = seconds;
      }
      else if ((arguments.command == "drive") && has_value && (argument == "--as"))
      {
         const auto kind = driveKindFromName(argv[++i]);
         if (!kind)
         {
            return std::nullopt;
         }
         arguments.drive.kind = *kind;
      }
      else if ((arguments.command == "drive") && ((argument == "--flip") || (argument == "--free")))
      {
         ((argument == "--flip") ? arguments.drive.flipped : arguments.drive.free) = true;
      }
      else if ((arguments.command == "wear") && (argument == "--kind") && has_value)
      {
         arguments.wear_kind = argv[++i];
      }
      else if ((arguments.command == "wear") && has_value &&
               ((argument == "--amount") || (argument == "--size") || (argument == "--unevenness") || (argument == "--seed")))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 1) || (numbers->front() < 0.0f))
         {
            return std::nullopt;
         }
         auto& options = arguments.wear;
         auto& target = (argument == "--amount") ? options.amount
                        : (argument == "--size") ? options.size
                        : (argument == "--seed") ? options.seed
                                                 : options.unevenness;
         target = numbers->front();
      }
      else if (sky_options && (argument == "--sky") && has_value)
      {
         const std::string_view value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         arguments.sky.enabled = (value == "on");
      }
      else if (sky_options && (argument == "--sun") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 2))
         {
            return std::nullopt;
         }
         arguments.sky.sun = *numbers;
      }
      else if (sky_options && has_value && (arguments.sky.number(argument) != nullptr))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 1))
         {
            return std::nullopt;
         }
         *arguments.sky.number(argument) = numbers->front();
      }
      else if (water_options && (argument == "--water") && has_value)
      {
         const std::string_view value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         arguments.water.enabled = (value == "on");
      }
      else if (water_options && (argument == "--waves") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() < 2) || (numbers->size() > 3))
         {
            return std::nullopt;
         }
         arguments.water.waves = *numbers;
      }
      else if (water_options && (argument == "--wave-stretch") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || numbers->empty() || (numbers->size() > 2))
         {
            return std::nullopt;
         }
         arguments.water.stretch = *numbers;
      }
      else if (water_options && (argument == "--breaker") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() < 2) || (numbers->size() > 4))
         {
            return std::nullopt;
         }
         arguments.water.breaker = *numbers;
      }
      else if (water_options && ((argument == "--water-color") || (argument == "--deep-color")) && has_value)
      {
         auto& target = (argument == "--deep-color") ? arguments.water.deep_color : arguments.water.color;
         target = colortext::parseColor(argv[++i]);
         if (!target)
         {
            return std::nullopt;
         }
      }
      else if (water_options && has_value &&
               ((argument == "--water-level") || (argument == "--clear-depth") || (argument == "--deep-depth") || (argument == "--foam") ||
                (argument == "--splash")))
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 1))
         {
            return std::nullopt;
         }
         auto& target = (argument == "--water-level")   ? arguments.water.level
                        : (argument == "--clear-depth") ? arguments.water.clear_depth
                        : (argument == "--deep-depth")  ? arguments.water.deep_depth
                        : (argument == "--foam")        ? arguments.water.foam
                                                        : arguments.water.splash;
         target = numbers->front();
      }
      else if ((argument == "--shutter") && has_value)
      {
         arguments.shutter = std::strtof(argv[++i], nullptr);
      }
      else if ((arguments.command == "render") && (argument == "--denoise") && has_value)
      {
         const std::string_view value = argv[++i];
         if ((value != "on") && (value != "off"))
         {
            return std::nullopt;
         }
         arguments.denoise = (value == "on");
      }
      else if ((argument == "--vignette") && has_value)
      {
         arguments.vignette = std::strtof(argv[++i], nullptr);
      }
      else if ((argument == "--haze") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 4))
         {
            return std::nullopt;
         }
         arguments.haze.assign(numbers->begin(), numbers->end());
      }
      else if ((arguments.command == "render") && (argument == "--guides") && has_value)
      {
         const auto lines = cameraguides::linesFromText(argv[++i]);
         if (!lines)
         {
            return std::nullopt;
         }
         const auto reference = arguments.guides.size_reference;
         arguments.guides = *lines;
         arguments.guides.size_reference = reference;
      }
      else if ((arguments.command == "render") && (argument == "--size-reference") && has_value)
      {
         const auto reference = cameraguides::sizeReferenceFromName(argv[++i]);
         if (!reference)
         {
            return std::nullopt;
         }
         arguments.guides.size_reference = *reference;
      }
      else if ((arguments.command == "place-camera") && (argument == "--crossing") && has_value)
      {
         const auto corner = cameraguides::cornerFromName(argv[++i]);
         if (!corner)
         {
            return std::nullopt;
         }
         arguments.crossing = *corner;
      }
      else if ((arguments.command == "place-camera") && (argument == "--horizon") && has_value)
      {
         const auto line = cameraguides::horizonFromName(argv[++i]);
         if (!line)
         {
            return std::nullopt;
         }
         arguments.horizon = *line;
      }
      else if (((arguments.command == "render") || (arguments.command == "place-camera")) && (argument == "--camera") && has_value)
      {
         const auto numbers = numberList(argv[++i]);
         if (!numbers || (numbers->size() != 8))
         {
            return std::nullopt;
         }
         arguments.free_camera.assign(numbers->begin(), numbers->end());
      }
      else if ((argument == "--exposure") && has_value)
      {
         arguments.exposure = std::strtof(argv[++i], nullptr);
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
      else if ((arguments.command == "parts") && (argument == "--group") && has_value)
      {
         arguments.part_list.group = argv[++i];
      }
      else if ((arguments.command == "parts") && !argument.starts_with("--"))
      {
         arguments.part_list.search += argument + " ";
      }
      else if ((arguments.command == "save-part") && has_value && (argument == "--name"))
      {
         arguments.save_part.name = argv[++i];
      }
      else if ((arguments.command == "add-part") && has_value && (argument == "--set"))
      {
         arguments.add_part.settings.emplace_back(argv[++i]);
      }
      else if ((arguments.command == "add-part") && has_value &&
               ((argument == "--type") || (argument == "--at") || (argument == "--rotation") || (argument == "--name") ||
                (argument == "--after") || (argument == "--on") || (argument == "--from") || (argument == "--to")))
      {
         std::string& target = (argument == "--type")       ? arguments.add_part.type
                               : (argument == "--at")       ? arguments.add_part.position
                               : (argument == "--rotation") ? arguments.add_part.rotation
                               : (argument == "--after")    ? arguments.add_part.after
                               : (argument == "--on")       ? arguments.add_part.on
                               : (argument == "--from")     ? arguments.add_part.from
                               : (argument == "--to")       ? arguments.add_part.to
                                                            : arguments.add_part.name;
         target = argv[++i];
      }
      else if ((arguments.command == "undo") && (argument == "--steps") && has_value)
      {
         arguments.undo_steps = std::atoi(argv[++i]);
      }
      else if ((arguments.command == "undo") && (argument == "--list"))
      {
         arguments.undo_list = true;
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
   const auto given = [&](const char* option) { return std::ranges::contains(arguments.retopology_given, option); };
   if (given("--tolerance") && !given("--budget"))
   {
      arguments.retopology.budget = 0;  // a tolerance alone sizes each object by it
   }
   return arguments;
}
