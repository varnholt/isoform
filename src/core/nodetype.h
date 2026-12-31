#ifndef NODETYPE_H
#define NODETYPE_H

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/creationsteps.h"
#include "core/parameter.h"

/// \brief the three kinds of nodes in the library; the kind comes from the library folder.
enum class NodeKind
{
   Primitive,  //!< library/primitives: defines float sdf(vec3 p)
   Modifier,   //!< library/modifiers: defines vec3 warp(vec3 p) and/or float adjust(float d, vec3 p)
   Operation,  //!< library/operations: defines float combine(float a, float b), optionally float weight(float a, float b)
   Profile,    //!< library/profiles: a 2D shape in the XY plane, defines float sdf2d(vec2 p)
   Material,   //!< library/materials: a surface look, defines Look material(SurfaceInfo info)
   Mask,       //!< library/masks: where a material layer shows, defines float mask(SurfaceInfo info) in 0..1
   Pattern,    //!< library/patterns: a relief for a material layer's bump, defines float pattern(SurfaceInfo info) in 0..1
};

/// \brief the bump a material brings along when it is picked (its @bump line); an empty pattern means none.
struct DefaultBump
{
   std::string pattern;    //!< id of a pattern node
   float strength = 0.5f;  //!< mm: how high the pattern's relief stands
   float shade = 0.5f;     //!< 0..1: how much darker the low parts of the relief are
};

/// \brief which boolean an operation performs; one mode has several blend styles.
enum class BooleanMode
{
   Union,
   Subtract,
   Intersect,
};

/// \brief the material a ready-made part comes with (its @dress line).
struct DefaultLook
{
   std::string material;                     //!< library/materials id; empty: steel
   std::map<std::string, glm::vec3> values;  //!< by parameter name; the others keep their defaults
};

/// \brief how a pattern moves the surface when the Library puts it on a shape (its @relief line).
struct DefaultRelief
{
   float strength = 1.0f;  //!< mm outwards where the pattern is 1
   float detail = 1.0f;    //!< mm: the shortest distance in which the pattern goes from 0 to 1
};

/// \brief one node from the library: its metadata and GLSL code.
///
/// A node file starts with a header of `// @key value` lines, then plain GLSL:
///   // @node box                  unique id (required)
///   // @name Box                  UI name (defaults to the id)
///   // @category Standard Primitives  grouping in the create panel
///   // @order 10                  place in its category (lower first); a category sits where its first node does
///   // @tags allen, cap screw    makes a primitive or pattern a ready-made part: other words the Library finds it by
///   // @dress basic color=0.4,0.3,0.1 roughness=0.9   parts only: the material a new part gets (default: steel)
///   // @cutter                    a part that is a hole: adding it subtracts it from the shapes above it
///   // @replaced_by hex_bolt     an old node: scenes load it, the menus leave it out (sets @hidden)
///   // @retired                   the same for a node that nothing replaces
///   // @hidden                    part of an assembly (core/assemblies.h): scenes load it, the Create panel and menu
///                                 leave it out
///   // @icon twist                modifiers: a built-in icon for the editor's lists (unknown or none: a generic one)
///   // @mode union                operations only: union | subtract | intersect
///   // @blend smooth              operations only: blend style id, e.g. sharp | smooth | chamfer
///   // @bump noise_relief strength=0.8 shade=0.6   materials only: picking the material also fills the layer's bump
///                                 with this pattern (its default values), relief height in mm and shading 0..1
///   // @relief strength=-1.5 detail=0.4   patterns with @tags only: the Pattern Displacement the Library puts them on a
///                                 shape with, in mm: how far it moves the surface and the pattern's smallest detail
///   // @space parent              modifiers only: warp in the parent's space, before the object's own move, turn and
///                                 scale, on the side of the parent's axes where the object's pivot is (default: local)
///   // @param size vec3 length 20 20 20 min=0 max=100 label="Size"
///   // @create base(size.x, size.y) height(size.z)   primitives and profiles: drag creation steps (creationsteps.h)
/// Profiles (library/profiles) define float sdf2d(vec2 p). A shape whose base is a profile needs exactly one lift
/// modifier on its stack; modifiers below the lift are 2D (warp2d/adjust2d), the ones above are 3D (warp/adjust).
/// Param types: float vec2 vec3 bool points balls. Units: length angle scalar count color.
/// Patterns (library/patterns) define float pattern(SurfaceInfo info): a relief height in 0..1 that a material layer's
/// bump turns into small shading detail (the normal tilts, low parts darken); the shape itself does not change.
/// Materials, masks and patterns get a SurfaceInfo (world position, local position, world normal) and may call map() and the
/// helpers of shaders/surface.glsl (noise, fbm, surfaceCurvature, surfaceOcclusion).
/// Parameters are available inside the entry functions under their own names; the generator passes
/// them as extra function arguments. Other helper functions in the file must have unique names.
/// The distance helpers of shaders/sdf.glsl (sdRoundBox2, sdCross2, sdEllipsoid, sdSegment2, extrudeRound, smin,
/// smax) are part of every scene; use them instead of copying them, and do not redefine them.
struct NodeType
{
   std::string id;
   std::string name;
   std::string category;
   std::string replaced_by;        //!< @replaced_by: the node to use instead; scenes still load this one, menus leave it out
   bool retired = false;           //!< @retired or @replaced_by: scenes still load this node, menus leave it out
   std::vector<std::string> tags;  //!< @tags: other words to find a ready-made part by; a primitive or pattern with tags is a part
   bool cutter = false;            //!< @cutter: a hole; added as a subtraction
   int order = 1000;               //!< place in the create panel within its category
   bool hidden = false;            //!< @hidden: left out of the Create panel and menu, e.g. a part of an assembly
   std::string icon;               //!< built-in icon name from @icon; empty: the editor shows a generic one
   NodeKind kind = NodeKind::Primitive;
   BooleanMode mode = BooleanMode::Union;  //!< operations only
   std::string blend;                      //!< operations only
   std::vector<ParameterSpec> parameters;
   std::vector<CreationStep> creation;  //!< drag creation steps; empty: the shape is placed by a click
   std::string code;                    //!< GLSL after the header, unchanged
   std::string origin;                  //!< where it came from (embedded path or file path), for error messages
   DefaultBump bump;                    //!< materials only: the bump picking the material gives a layer
   DefaultLook dress;                   //!< parts only: the material the part comes with
   DefaultRelief relief;                //!< patterns only: how Pattern Displacement starts out when the Library applies it

   bool has_sdf = false;         //!< primitive entry point found
   bool has_lamp = false;        //!< primitive tells where its glowing surface is: vec3 lamp(vec3 p, vec4 random, out vec3
                                 //!< normal, out float area) returns a random point of it, for light paths to aim at;
                                 //!< float lampArea(vec3 p, vec3 point) returns the area lamp() gives for that point
   bool has_warp = false;        //!< modifier changes the point before evaluation
   bool has_copies = false;      //!< modifier repeats a shape or a group's members at places of its own: int copyCount(vec3 p),
                                 //!< CopyPlace copyPlace(vec3 p, int index, float nearest), float copiesBeyond(vec3 p); they
                                 //!< also get the node's measured ground (shaders/copies.glsl) as int ground
   bool has_adjust = false;      //!< modifier changes the distance after evaluation
   bool carves = false;          //!< modifier only takes material away: float carve(float d, vec3 p, inout float steepness)
   bool limits_cuts = false;     //!< modifier keeps the carving ones after it to a part of the shape:
                                 //!< float cutShare(vec3 p, inout float steepness)
   bool has_combine = false;     //!< operation entry point found
   bool has_weight = false;      //!< operation tells how much of b's material shows
   bool has_surround = false;    //!< operation raises the ground around b (see shaders/heapedground.glsl)
   bool has_sdf2d = false;       //!< profile entry point found
   bool has_warp2d = false;      //!< 2D modifier: vec2 warp2d(vec2 p), works below a lift on a profile's stack
   bool has_adjust2d = false;    //!< 2D modifier: float adjust2d(float d, vec2 p)
   bool parent_space = false;    //!< modifier works in the parent's space, before the object's transform (@space parent)
   bool has_material = false;    //!< material entry point found
   bool has_mask = false;        //!< mask entry point found
   bool has_pattern = false;     //!< pattern entry point found
   bool reads_pattern = false;   //!< modifier moves the surface by a pattern node: bool near(float d) tells whether the
                                 //!< pattern is needed at distance d, float adjust(float d, vec3 p, float height) gets it
   bool moves_one_side = false;  //!< a modifier that reads a pattern and can move only the side it faces: vec3
                                 //!< reliefShift(float height, vec3 facing) tells where to read the unmoved shape again,
                                 //!< float reliefJoin(float d, float moved) joins the two distances
   bool has_lift = false;        //!< lift modifier: float lift(vec3 p) turns the 2D profile below it into a solid by
                                 //!< calling float profile(vec2 q) (extrude, revolve, sweep)

   bool has_coordinates = false;     //!< primitive tells how its surface is built: SurfaceCoordinates coordinates(vec3 p)
                                     //!< (shaders/surface_coordinates.glsl), for patterns that run in rows; a modifier
                                     //!< changes them: SurfaceCoordinates coordinates(vec3 p, SurfaceCoordinates shape)
   bool reads_coordinates = false;   //!< material, mask or pattern reads info.coordinates, so they are worked out for it
   bool uses_wear_helpers = false;   //!< the code calls the helpers of shaders/wear.glsl
   bool reads_shape_normal = false;  //!< mask asks for the surface's direction in the layer's space (wearShapeNormal())

   /// \brief returns true for modifiers that work on a 2D profile (below the lift).
   bool isProfileModifier() const;

   /// \brief returns true for modifiers that turn a profile into a solid.
   bool isLift() const;

   /// \brief returns the index of the named parameter or -1.
   int parameterIndex(std::string_view parameter_name) const;

   /// \brief returns the index of the points parameter (there is at most one) or -1.
   int pointListIndex() const;

   /// \brief returns the index of the text parameter, or -1 when the type has none.
   int textIndex() const;

   /// \brief returns the index of the balls parameter (there is at most one) or -1.
   int ballListIndex() const;
};

/// \brief parses a node file; returns nothing and fills error when the header or entry points are wrong.
std::optional<NodeType> parseNodeType(std::string_view text, NodeKind kind, std::string_view origin, std::string& error);

#endif  // NODETYPE_H
