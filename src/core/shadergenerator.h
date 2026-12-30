#ifndef SHADERGENERATOR_H
#define SHADERGENERATOR_H

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/bounds.h"
#include "core/scene.h"

/// \brief how parameter values get into the generated code.
enum class ParameterBinding
{
   Live,   //!< values are read from P[i] in the shader storage buffer at binding 0; only a change of structure needs a recompile
   Baked,  //!< values are written into the code as literals (Shadertoy, files)
};

/// \brief GLSL for one scene.
///
/// The code defines, in this order:
///   - in Live mode: `layout(std430, binding = 0) readonly buffer SceneParameters { float P[]; };`
///   - `struct Surface { float distance; vec3 color; float roughness; float metallic; vec3 emission; float transmission;
///     float object_id; };` (transmission 0 is opaque, 1 fully see-through)
///   - shaders/surface.glsl (SurfaceInfo, Look, noise and edge helpers for materials); set `surface_normal` before
///     calling mapSurface() so materials and masks know which way the surface faces
///   - when a node has a points parameter: `int pointListCount(int list)` and `vec3 pointListPoint(int list, int i)`
///     (x, y, rounding), and the outline's pieces built from them: `int pointListPieceCount(int list)` and
///     `void pointListPiece(int list, int i, out vec2 start, out vec2 tangent, out vec2 end, out vec3 bound)` (bound:
///     a circle around the piece, centre and radius), and the pieces that matter near x: `int pointListCell(int list,
///     vec2 x, out int first)` with `int pointListCellPiece(int k)` (-1 outside the grid: all pieces), reading P[] (in Baked mode the
///     constant array point_lists holds the lists)
///   - for a text parameter: `float textDistance(int text, vec2 x)`, the distance to letters 1 high
///   - the library functions the scene uses, renamed per node type
///   - one distance function per group, and per shape a distance function and a look function that it may share with
///     shapes built alike (they read their values from P[] relative to an argument)
///   - `float map(vec3 p)`: signed distance in millimetres at a world point (Z is up)
///   - `Surface mapSurface(vec3 p)`: distance plus the material and the id of the object whose surface is nearest
///   - `float mapTransmission(vec3 p)`: how see-through the surface at p is (mapSurface(p).transmission, cheaper)
/// An empty scene maps to a large positive distance (1e9) and object id -1.
/// Voxel (sculpted) objects (SceneObject::Kind::Volume) sample `layout(binding = N) uniform sampler3D volume_<id>;` in
/// both modes, where N is first_volume_texture_unit plus the index of the id in GeneratedScene::volume_object_ids; every
/// program that runs the code binds GeneratedScene::volumes there first (gpu/volumetextures.h). Code with sculpted
/// objects needs GLSL 4.50 and those textures, so the Shadertoy export leaves them out.
/// Objects with an entry in the bounds map are skipped cheaply while the point is far from their box, and objects whose
/// modifiers shrink the distance (Twist, Taper) report at least the distance to their box.
/// The code has no #version line, so it can be placed into a viewport shader, a compute shader or a Shadertoy tab.
/// Baked code without sculpted objects is valid GLSL ES 3.00 and GLSL 4.50.
/// \brief what colours the surface of a voxel object besides its material: its painted colour, and its mask (shown
/// darker in the editor).
/// The generated code reads it from `layout(binding = surfaceColorTextureUnit(i)) uniform sampler3D colors_<id>;`, an
/// RGBA texture on the volume's grid that holds a colour to add (rgb) and how much of the material's colour it
/// replaces (a); gpu/volumetextures.h fills it.
struct SculptSurfaceColors
{
   int object_id = 0;
   std::shared_ptr<const VoxelVolume> volume;  //!< the grid the colours sit on
   SparseGrid<std::uint8_t> mask;
   SparseGrid<std::uint32_t> paint;  //!< RGBA bytes, A: how much the paint covers the material
   bool operator==(const SculptSurfaceColors&) const = default;
};

/// \brief the functions of earlier editing code that a new build keeps even when no part uses them any more.
///
/// Removing the last part of a kind would otherwise change the code, and a graphics driver that has never seen the new
/// code builds all of it again (seconds for a big scene, see #9). Kept functions cost nothing while no part calls them.
/// Filled by generateSceneCode for GroupLayout::Editing; pass it back to the next build of the same document.
struct KeptCode
{
   std::map<std::string, std::string> shapes;  //!< with what they call: profiles, lifts, looks and their transmission
   std::map<std::string, std::string> profiles;
   std::map<std::string, std::string> lifts;
   std::map<std::string, std::string> looks;
   std::map<std::string, std::string> transmissions;
   std::map<std::string, std::string> groups;
   std::map<std::string, std::pair<std::string, std::string>> operations;
   std::map<std::string, std::string> surrounds;
   std::set<std::string> node_types;  //!< library nodes whose functions they call
   bool point_lists = false;
   bool ball_lists = false;
   bool surface_coordinates = false;  //!< SurfaceInfo carried the surface coordinates, so the functions pass them
   int deepest_group = 0;
};

struct GeneratedScene
{
   std::string code;
   std::vector<float> parameters;      //!< Live mode: the contents of P[]; empty in Baked mode
   std::vector<std::string> errors;    //!< unknown node types and similar; the affected objects are left out
   std::vector<std::string> warnings;  //!< notes that do not stop the scene, e.g. lights left out of the shader
   std::vector<std::shared_ptr<const std::string>> images;
   std::vector<int> volume_object_ids;                       //!< voxel objects in texture-unit order (Live mode)
   std::vector<std::shared_ptr<const VoxelVolume>> volumes;  //!< their volumes, in the same order
   bool animated = false;                            //!< generateShadertoyCode: call animateScene(t) with the scene time before map()
   std::vector<std::string> shape_sizes;             //!< Baked mode: all sizes that looks measure the shape with (shapeAround()), if known
   bool see_through = false;                         //!< some surface may let light through, see mapTransmission()
   std::vector<SculptSurfaceColors> surface_colors;  //!< painted or masked voxel objects, see surfaceColorTextureUnit
   KeptCode kept;                                    //!< GroupLayout::Editing: what the next build of this document keeps, see KeptCode
};

/// \brief the texture unit of the first sculpted object's volume; units below are taken by images and stored distances.
constexpr int first_volume_texture_unit = 16;

/// \brief the most sculpted objects one scene code can show (desktop GPUs offer 32 texture units per shader stage;
/// WebGL 2 offers 32 in all, and the browser build reads its scene tables from the units above these).
#ifdef __EMSCRIPTEN__
constexpr int max_volume_textures = 4;
#else
constexpr int max_volume_textures = 16;
#endif

/// \brief the texture unit of the i-th entry of GeneratedScene::surface_colors: they share the sculpted objects' units,
/// handed out from the top down.
constexpr int surfaceColorTextureUnit(int i)
{
   return first_volume_texture_unit + max_volume_textures - 1 - i;
}

/// \brief how live code combines the members of a group.
enum class GroupLayout
{
   Tables,    //!< fixed loops read each group's members from a table in P[]: parts of known kinds can come, go and change
              //!< groups without new code
   Editing,   //!< tables, and the code also holds the standard shapes (box, sphere, ...), so creating the first one needs
              //!< no new code either (the editor's viewport)
   Unrolled,  //!< every group gets its own straight-line function: faster to draw, but new code on every change of
              //!< structure (one-off renders and measurements)
};

/// \brief the layout for a one-off render or measurement of a scene: Unrolled, unless it has so many objects (scattered
/// stones) that the driver would need minutes for straight-line code.
GroupLayout oneOffLayout(const Scene& scene);

/// \brief builds the GLSL for the visible part of a scene. The group layout only matters for live code; kept (from the
/// last build, GroupLayout::Editing only) adds the functions that build had, so removing parts keeps the code.
GeneratedScene generateSceneCode(
   const Scene& scene,
   const NodeLibrary& library,
   ParameterBinding binding,
   const ObjectBoundsMap* bounds = nullptr,
   GroupLayout groups = GroupLayout::Tables,
   const KeptCode* kept = nullptr
);

/// \brief builds live code like generateSceneCode for the viewport's surface checker (SURFACE_CHECK, see
/// shaders/viewport.glsl): every look returns its shape's surface coordinates instead of its colours.
GeneratedScene generateSurfaceCheckCode(
   const Scene& scene,
   const NodeLibrary& library,
   const ObjectBoundsMap* bounds = nullptr,
   GroupLayout groups = GroupLayout::Tables,
   const KeptCode* kept = nullptr
);

/// \brief builds the Baked code of the Shadertoy export, in the form that drivers build fast (ShaderForm::Shadertoy). In a
/// scene that moves, the animated values (Scene::animation) follow the scene time: the code defines
/// `void animateScene(float t)`, which must be called with the scene time in seconds (animation::sceneTime) before
/// map() or mapSurface(), once per pixel. Values without a track stay literals, so a still scene costs nothing more.
/// Lights move too: their transform, the groups around them and their colour follow the tracks.
/// Objects with an entry in the bounds map are skipped far from their box, as in generateSceneCode; leave out the boxes
/// of whatever moves.
GeneratedScene generateShadertoyCode(const Scene& scene, const NodeLibrary& library, const ObjectBoundsMap* bounds = nullptr);

/// \brief builds code whose map() is only the given object (in world space), e.g. to measure its bounds.
GeneratedScene generateObjectCode(const Scene& scene, const NodeLibrary& library, int object_id);

/// \brief builds code like generateObjectCode whose looks return their shapes' surface coordinates, as
/// generateSurfaceCheckCode does (SurfaceSampler::sampleCoordinates reads them).
GeneratedScene generateObjectSurfaceCheckCode(const Scene& scene, const NodeLibrary& library, int object_id);

#endif  // SHADERGENERATOR_H
