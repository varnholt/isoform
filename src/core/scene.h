#ifndef SCENE_H
#define SCENE_H

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/animation.h"
#include "core/geartrain.h"
#include "core/heightgrid.h"
#include "core/nodelibrary.h"
#include "core/sculptlayers.h"
#include "core/skeleton.h"
#include "core/voxelvolume.h"

/// \brief a node type used in the scene with its own parameter values.
/// \brief a hand fix of how one part's rows lie (Surface Map): applied to the coordinates the map gives, so an artist
/// can set where a part's rows start, which way they go round and where its seam lies without a UV editor.
struct SurfacePartFix
{
   int part = 0;                    //!< the part it fixes, as SurfaceCoordinates.part counts them
   bool from_other_end = false;     //!< the rows start at the part's other end (the pattern stays the right way round)
   bool reversed = false;           //!< the rows go round the other way
   float seam_turn_degrees = 0.0f;  //!< how far the seam is turned round the part

   bool operator==(const SurfacePartFix&) const = default;
};

struct NodeInstance
{
   std::string type_id;                     //!< id of the NodeType in the library
   std::vector<glm::vec3> values;           //!< one per parameter of the type, in its order; unused components are 0
   bool enabled = true;                     //!< a disabled modifier is skipped, like the light bulb in a 3ds Max stack
   std::vector<glm::vec3> points;           //!< the points parameter's list, if the type has one: x, y, corner rounding (mm; -1: smooth)
   std::vector<SkeletonBall> balls;         //!< the balls parameter's tree, if the type has one (a Skeleton shape)
   std::string text;                        //!< the text parameter's text, if the type has one (UTF-8, \n starts a new line)
   std::vector<NodeInstance> pattern;       //!< modifiers that read a pattern (Pattern Displacement): the pattern node, or empty
   HeightGrid ground;                       //!< modifiers that repeat copies over a ground (Scatter Field): the measured ground
   std::vector<SurfacePartFix> part_fixes;  //!< a Surface Map's fixes per part, at most one per part; empty: none

   /// \brief creates an instance with the type's default values.
   static NodeInstance fromType(const NodeType& type);
};

/// \brief where an object sits relative to its parent; positions are millimetres, rotations degrees.
struct Transform
{
   glm::vec3 position{0.0f};
   glm::vec3 rotation_degrees{0.0f};  //!< applied X, then Y, then Z
   glm::vec3 scale{1.0f};
   float turn_degrees = 0.0f;  //!< about the object's own Z axis, before the rotation: a wheel turning on its axle
   float tick_degrees = 0.0f;  //!< added to the turn, not saved: how an escapement makes the first wheel of a train tick

   /// \brief returns the matrix from this object's space to its parent's space.
   glm::mat4 toParent() const;

   /// \brief the position, rotation and scale of a matrix without shear; the inverse of toParent().
   /// \param turn_degrees how much of the rotation is the object's own turn; the rest becomes rotation_degrees
   static Transform fromMatrix(const glm::mat4& matrix, float turn_degrees = 0.0f);
};

/// \brief one layer of a shape's material stack: a look from library/materials, shown where its mask says.
///
/// The bottom layer (index 0) is the base and covers everything; its mask is ignored. Each layer above is
/// blended over the result by mask * amount, so "painted metal, worn at the edges" is a base plus one layer.
/// \brief the space a material layer's pattern (look and mask) is laid out in.
enum class MaterialSpace
{
   Object,           //!< the shape as placed, before any modifier: stretching or bending the shape leaves the pattern as it is
   FollowModifiers,  //!< the shape's own space after its modifiers: the pattern stretches and bends with the shape
   World,            //!< scene coordinates: the pattern stays put while the shape moves through it
   AlongSurface,     //!< the shape's surface coordinates in mm: x round each part, y along it; Object on shapes without them
};

/// \brief the name of a material space in scene files, and back; unknown names give nothing.
const char* materialSpaceName(MaterialSpace space);
std::optional<MaterialSpace> materialSpaceFromName(const std::string& name);

/// \brief the image projection that lays the picture out by the shape's surface coordinates: a decal
constexpr int image_projection_surface = 4;

struct ImageMapping
{
   std::shared_ptr<const std::string> bytes;
   std::string name;
   int projection = 0;  // triplanar, XZ, YZ, XY, surface (image_projection_surface)
   float width = 50;
   float angle = 0;
   float x = 0, y = 0;
   float opacity = 1;
   bool repeat = true;
   int part = -1;  // surface projection only: the part it lies on (SurfaceCoordinates.part), -1 for every part
};

/// \brief a material layer's bump, like the bump map slot of a 3ds Max material: a pattern node whose relief tilts the
/// shading normal and darkens the low parts. The shape itself does not change; mesh exports leave the bump out.
struct BumpMapping
{
   NodeInstance pattern;   //!< a pattern node; an empty type id means no bump
   float strength = 0.5f;  //!< mm: how high the relief stands
   float shade = 0.5f;     //!< 0..1: how much darker the low parts are

   bool empty() const
   {
      return pattern.type_id.empty();
   }
};

struct MaterialLayer
{
   NodeInstance look;  //!< a material node
   NodeInstance mask;  //!< a mask node; an empty type id means everywhere
   float amount = 1.0f;
   bool invert_mask = false;                     //!< the layer shows where the mask is 0; look.enabled switches the layer off
   MaterialSpace space = MaterialSpace::Object;  //!< where the look and the mask are laid out
   ImageMapping image;
   BumpMapping bump;  //!< empty unless a pattern is picked

   /// \brief gives the layer a material with its default values. A material with a @bump line also
   /// fills the bump with its pattern; a bump that the previous material brought along goes when the new one has none.
   void setLook(const NodeType& material, const NodeLibrary& library);
};

/// \brief how a scene light shines, named after the standard lights of 3ds Max.
enum class LightType
{
   Directional,  //!< Target Direct / Sun: parallel rays along the object's -Z axis, from any distance
   Point,        //!< Omni: shines in all directions from the object's position, fading out at its range
   Spot,         //!< Target Spot: a cone around the object's -Z axis, with a bright centre and a soft edge
};

/// \brief the name of a light type in scene files, and back; unknown names give nothing.
const char* lightTypeName(LightType type);
std::optional<LightType> lightTypeFromName(const std::string& name);

/// \brief settings of a light placed in the scene; like 3ds Max's General, Intensity and Spotlight parameters.
struct Light
{
   static constexpr int max_in_scene = 8;  //!< lights beyond this are left out of the shader
   static constexpr float max_hotspot_degrees = 89.0f;
   static constexpr float max_falloff_degrees = 89.9f;

   LightType type = LightType::Directional;
   glm::vec3 color{1.0f, 0.96f, 0.9f};  //!< linear colour of the light
   float intensity = 1.0f;              //!< multiplier: 1 is the normal brightness; see defaultLight()
   float range = 2000.0f;               //!< millimetres: point and spot lights fade out towards this distance
   float hotspot_degrees = 30.0f;       //!< spot only: full brightness inside this half angle
   float falloff_degrees = 45.0f;       //!< spot only: no light outside this half angle
   float softness = 10.0f;              //!< millimetres: how large the lamp is, which widens the shadow edge (3ds Max's Size)
   bool cast_shadows = true;
};

/// \brief a light of this type as the editor creates it.
Light defaultLight(LightType type);

/// \brief brings every value into its valid range: the spot cone stays whole, sizes and brightness stay positive.
void clampLight(Light& light);

/// \brief one entry of the scene tree: a shape, a group whose children are combined in order, or a light.
///
/// Inside a group the children are combined top to bottom: the first visible child is the base, every
/// later child is added, subtracted or intersected with the result so far, as its operation says.
/// Lights take no part in that combination: they only shine, and their transform aims them (they shine
/// along their own -Z axis, so a light with no rotation points straight down).
/// Every object has a modifier stack (index 0 sits directly on the shape, the last entry is on top) and
/// a transform. Evaluation order for a point: parent space -> transform -> modifiers top to bottom ->
/// shape or children.
struct SceneObject
{
   enum class Kind
   {
      Shape,
      Group,
      Volume,  //!< a voxel object: a sampled distance field that can be sculpted; cannot go to Shadertoy
      Light,   //!< a lamp: it has no surface, it lights the other objects
   };

   int id = 0;  //!< unique in the scene and stable across save and load; 0 is the root
   std::string name;
   Kind kind = Kind::Shape;
   bool visible = true;
   NodeInstance shape;                   //!< shapes only: the primitive
   NodeInstance operation;               //!< how this object combines with the siblings before it
   std::vector<NodeInstance> modifiers;  //!< bottom (index 0) to top
   Transform transform;
   Drive drive;                                //!< what turns this object, if anything does; see geartrain
   std::vector<MaterialLayer> material;        //!< shapes only, bottom (base) to top; empty: the default grey look
   std::vector<SceneObject> children;          //!< groups only
   std::shared_ptr<const VoxelVolume> volume;  //!< voxel objects only; an edit makes a new volume with a higher revision
   SculptLayers sculpt_layers;                 //!< voxel objects only; with layers, volume is their sum (see sculptlayers)
   SparseGrid<std::uint8_t> sculpt_mask;       //!< voxel objects only: 0 free to 255 protected from the brushes
   SparseGrid<std::uint32_t> sculpt_paint;     //!< voxel objects only: painted colour, RGBA bytes (A: how much it covers)
   Light light;                                //!< lights only
};

/// \brief true when the object is a visible shape, or a visible group holding one; lights have no surface.
bool hasVisibleGeometry(const SceneObject& object);

// Editor guides live outside the object tree. Undo snapshots share the original compressed file.
struct ImageReference
{
   enum class Plane
   {
      Front,
      Left,
      Top
   };
   std::string name;
   std::shared_ptr<const std::string> bytes;
   Plane plane = Plane::Front;
   glm::vec3 center{0.0f};
   float width_mm = 100.0f;
   float opacity = 0.4f;
   bool visible = true;
   static constexpr std::size_t max_bytes = 16 * 1024 * 1024;
};

/// \brief the whole model: a root group plus the id counter. Copyable, so undo can keep snapshots.
class Scene
{
public:
   Scene();
   std::vector<ImageReference> references;
   PictureLook picture;  //!< exposure, haze and lens flares of high quality pictures
   Animation animation;  //!< keyframes; the values in the tree are those of the time the editor shows

   /// \brief returns the root group (id 0); it has no operation and is never shown in the tree itself.
   SceneObject& root();
   const SceneObject& root() const;

   /// \brief returns the object with this id, or nullptr.
   SceneObject* find(int id);
   const SceneObject* find(int id) const;

   /// \brief returns the group containing the object, or nullptr for the root or an unknown id.
   SceneObject* parentOf(int id);

   /// \brief returns the objects from the root down to the object with this id; empty for an unknown id.
   std::vector<const SceneObject*> pathTo(int id) const;

   /// \brief returns the object's matrix from its own space to world space.
   glm::mat4 worldMatrix(int id) const;

   /// \brief creates a shape from a primitive with default values, named after the type plus a number.
   /// \return the new object; it is not in the tree yet
   SceneObject makeShape(const NodeType& primitive, const NodeType& operation);

   /// \brief creates an empty group.
   SceneObject makeGroup(const std::string& name, const NodeType& operation);

   /// \brief creates a light of the given type, named after it plus a number.
   SceneObject makeLight(LightType type);

   /// \brief inserts an object into a group at an index (clamped); returns its id.
   int insert(SceneObject object, int parent_id, int index);

   /// \brief removes an object and everything below it; returns false when the id is unknown or the root.
   bool remove(int id);

   /// \brief moves an object to another group and index; refuses to move a group into itself.
   bool move(int id, int new_parent_id, int index);

   /// \brief wraps the listed sibling objects into a new group at the place of the first one; returns the group id or 0.
   int groupObjects(const std::vector<int>& ids, const NodeType& operation);

   /// \brief returns a deep copy of an object with fresh ids, ready to insert.
   SceneObject duplicate(int id);

   /// \brief returns the next id that would be handed out (saved with the scene).
   int nextId() const;

   /// \brief sets the id counter, used when loading a saved scene.
   void setNextId(int next_id);

private:
   void assignFreshIds(SceneObject& object);

   SceneObject _root;
   int _next_id = 1;
};

/// \brief returns a base layer of the "basic" material (colour, roughness, metallic), e.g. for scenes saved before
/// material layers existed.
MaterialLayer basicMaterial(const NodeLibrary& library, const glm::vec3& color, float roughness, float metallic);

#endif  // SCENE_H
