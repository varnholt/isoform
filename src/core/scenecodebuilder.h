#ifndef SCENECODEBUILDER_H
#define SCENECODEBUILDER_H

#include "core/layertable.h"
#include "core/shadergenerator.h"

#include "core/outlinecurve.h"
#include "core/shaderform.h"
#include "core/similarcode.h"
#include "core/skeleton.h"

#include <glm/mat4x4.hpp>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

/// Internal to the shader generator (shadergenerator.cpp): the builder that writes one scene's GLSL, and what its parts
/// share. The builder's member functions live in files by topic: scenecodebuilder.cpp (objects, templates, the library
/// and the final assembly), scenecodegroups.cpp (groups and their member tables), scenecodelooks.cpp (materials and
/// mapSurface), scenecodelists.cpp (point, text and ball lists), scenecodeanimation.cpp (animated values),
/// scenecodelights.cpp (lights) and scenecodeculling.cpp (skipping objects far from their box).
namespace scenecode
{

constexpr auto empty_distance = "1e9";  // what an empty group or scene reports: far away from everything
constexpr auto large_literal = 1e30f;   // stands in for infinite values, which GLSL cannot spell
constexpr int grid_cells = 12;          // a point list's grid of pieces, along its longer side (outlinecurve::pieceGrid)
// values of one skeleton link in a ball list: both end balls, the bounding sphere, and the links hanging from it
constexpr std::size_t values_per_link = 14;
// what nodes see of a shape that does not say how its surface is built
constexpr auto no_surface_coordinates = "noSurfaceCoordinates()";

/// \brief how a ball list is laid out: links alone, as the distance reads them, or each link with its surface record.
enum class BallListLayout
{
   Links,
   WithSurfaces,
};

/// \brief returns code with every @P@ (the point a pattern or coordinates call is read at) replaced by point.
std::string withPoint(std::string code, const std::string& point);
/// \brief writes a float so GLSL reads it as a float, short where that loses nothing.
std::string floatLiteral(float value);

std::string joined(const std::vector<std::string>& parts);

/// \brief returns a function name for template code that depends on the code alone, not on the order the scene
/// lists its objects in: adding a part elsewhere keeps the names, and with them the program.
std::string templateName(const char* prefix, const std::string& key);

/// \brief how a group's members may be skipped while the point is far from their boxes.
struct CullContext
{
   bool allowed = true;   //!< false below a warp: its stretching makes world boxes say nothing about local distances
   float stretch = 1.0f;  //!< world millimetres per unit of the group's own space, at most
   float pull = 0.0f;     //!< how far modifiers above may move a distance towards zero, in the group's units
};

/// \brief a node instance ready to call: its type and the GLSL expressions of its parameter values.
struct NodeCall
{
   const NodeType* type = nullptr;
   std::string arguments;  //!< ", a, b" after the fixed arguments; empty when the node has no parameters
   std::string pattern;    //!< modifiers that read a pattern: the pattern's call, with @P@ for the point
};

/// \brief how a parent computes an object's distance: function(point + arguments).
struct ObjectCall
{
   std::string function;
   std::string arguments;  //!< ", a, b" after the point
   std::string kind;       //!< live code: the shape or group template a group's member table names
   std::size_t base = 0;   //!< live code: where the object's values start in P[]
   std::string look;       //!< the shape's look template, empty without a look
   std::size_t look_base = 0;
   bool one_record = false;  //!< for Shadertoy: it always leaves exactly one record of the look at a point (shaders/surfacetracking.glsl)

   std::string at(const std::string& point) const
   {
      return function + "(" + point + arguments + ")";
   }
};

/// \brief one combined child of a group: its id and how it joins the children before it.
struct GroupMember
{
   int id = 0;
   ObjectCall call;
   bool distance_only = false;
   NodeCall operation;                       //!< no type for the base
   std::string skip_distance;                //!< expression of the distance to the member's box in group units; empty when never skipped
   std::string skip_margin;                  //!< the member is skipped while skip_distance exceeds |d| plus this
   std::string operation_kind;               //!< live code: the operation template, empty for the base
   std::size_t operation_base = 0;           //!< live code: where the operation's values start in P[]
   bool collects_heaps = false;              //!< a heaped group whose members each get a heap of their own
   std::size_t heap_parts = 0;               //!< how many members such a group has
   std::optional<std::array<float, 8>> box;  //!< live code: lo, hi, to group units, margin; nothing when never skipped
};

/// \brief a light in world space, ready for the generated code.
struct CollectedLight
{
   Light light;
   glm::vec3 position{0.0f};
   glm::vec3 direction{0.0f, 0.0f, -1.0f};  //!< the way the rays travel
   bool casts_shadow = false;               //!< only the first few shadow casters are kept, for speed
   std::vector<const SceneObject*> chain;   //!< the objects from the root down to the light, which place it
};

/// \brief walks the tree and collects the visible lights in world space, parents first, at most Light::max_in_scene of them.
void collectLights(
   const SceneObject& object,
   const glm::mat4& parent_matrix,
   bool parent_visible,
   std::vector<CollectedLight>& lights,
   std::size_t& skipped,
   std::vector<const SceneObject*>& chain
);

/// \brief the sky's sun as a parallel light for the live view; no object places it.
CollectedLight sunLight(const Sky& sky);

/// \brief puts cast_shadows on the first shadow-casting lights only.
void limitShadowLights(std::vector<CollectedLight>& lights);

/// \brief a vec3 GLSL literal.
std::string vec3Literal(const glm::vec3& value);

/// \brief builds the code for one scene; one instance per generateSceneCode call.
class SceneCodeBuilder
{
public:
   SceneCodeBuilder(
      const NodeLibrary& library,
      ParameterBinding binding,
      const ObjectBoundsMap* bounds,
      GroupLayout groups,
      const Animation* animation = nullptr
   );

   GeneratedScene build(const Scene& scene);

   /// \brief keeps the functions of an earlier build in this one (see KeptCode); call before build().
   void keep(const KeptCode& kept);

   /// \brief builds the code for the viewport's surface checker (SURFACE_CHECK, see shaders/viewport.glsl): every look
   /// returns its shape's surface coordinates instead of its colours; call before build().
   void showSurfaceCheck();

   /// \brief writes the code for the Shadertoy export (see ShaderForm); call before build().
   void writeForShadertoy();
   /// \brief after build() for Shadertoy: no place of the scene shows more than one look, so writeOneRecord() would do.
   bool showsOneLook() const;
   /// \brief like writeForShadertoy(), for a scene that showsOneLook(): records only the nearest surface, which drivers build
   /// much faster (shaders/surfacerecord.glsl).
   void writeOneRecord();

private:
   /// \brief true when the code may be built for the viewport's cost view (COST_VIEW): only the viewport's live code
   /// carries the counters, so exports and the samplers stay as they were.
   bool costLive() const;

   bool forShadertoy() const;
   std::string trackShapeStatement(const std::string& distance) const;

   std::string preludeCode() const;

   /// \brief a switch over value with the given cases; nothing when there are none
   static std::string switchCode(const std::string& value, const std::string& cases);

   /// \brief live code: operationCombine() and operationWeight(), which a group's loop calls for its members
   std::string operationCode(const std::map<std::string, int>& kinds) const;

   /// \brief live code: per nesting depth the member dispatch member_<depth>() and a copy of every group template whose
   /// members it computes, deepest first, so each function is defined before it is called.
   std::string groupCode(const std::map<std::string, int>& kinds) const;

   /// \brief numbers the templates that code and member tables name: in name order, so the numbers depend on which
   /// templates the scene needs, not on where its objects are listed
   std::map<std::string, int> templateNumbers() const;

   /// \brief returns lookOf() and transmissionOf(), which dispatch to the shapes' look functions, and mapSurface() and
   /// mapTransmission(): the scene walked with surface_tracking set, then the looks of the shapes whose records are
   /// left, mixed by their weights. trackedSurface(d) is the second half alone, for a caller that walked the scene
   /// itself. Shadow rays only ask how see-through a surface is, and computing whole looks for
   /// them made the viewport much slower.
   std::string surfaceCode(const std::string& root_call, const std::string& remember_point, const std::map<std::string, int>& kinds) const;
   /// \brief the end of surfaceCode() for a scene where every place shows a single look (shaders/surfacerecord.glsl)
   std::string oneRecordSurfaceCode() const;

   /// \brief GLSL for the scene lights: the struct, the count and sceneLight(i); in Live mode the light values sit in
   /// fixed slots of the parameter buffer, so moving or changing a light only changes values, not the code.
   std::string lightCode(const std::vector<CollectedLight>& lights);
   /// \brief GLSL for the scene's sky: its values and shaders/sky.glsl; in Live mode the values sit in the parameters.
   std::string skyCode(const Sky& sky);
   /// \brief GLSL for the scene's water: its values and shaders/water.glsl; in Live mode the values sit in the parameters.
   std::string waterCode(const Water& water);
   /// \brief returns GLSL for vectors that belong to the scene as a whole: literals, or in Live mode their place in the
   /// parameters, right behind the lights and what was asked for before.
   std::vector<std::string> sceneVectors(const std::vector<glm::vec3>& values);
   /// \brief the functions that find points on glowing shapes (see NodeType::has_lamp); empty without such shapes.
   std::string lampCode(const SceneObject& root);

   /// \brief in animated code: animateLights(), which moves the lights that tracks drive (their own transform, a group's
   /// around them, or their colour) to the scene time; empty when every light stands still.
   std::string animateLightsCode(const std::vector<CollectedLight>& lights);
   /// \brief the lines of animateLights() that set a light's keyed intensity, range, softness and spot cone.
   std::string animateLightNumbersCode(const CollectedLight& light, const std::string& at);

   /// \brief returns the helpers that read point lists: from P[] in Live mode, from a constant array in Baked mode.
   std::string pointListCode() const;

   /// \brief returns the number that starts a point list: its count and where its pieces start, then x, y and rounding
   /// per point; where the pieces start their count, then per piece its start, tangent, end and bounding circle
   /// (outlinecurve::pieces, outlinecurve::boundingCircle), so the shader does not build them for every evaluation.
   /// Live mode keeps room for max_list_points, so moving, adding and removing points only changes values, never the
   /// code. A list with Bezier handles keeps room for all of them flattened, so only its first handle changes the code.
   std::string pointList(const std::vector<glm::vec3>& points);

   /// \brief for Shadertoy: stores an outline as pieces that need the least code to read; returns where it starts.
   std::string shortPointList(const std::vector<glm::vec3>& points);

   /// \brief returns the number that starts a text's list: the same layout as a point list (pointList) without points,
   /// holding the pieces of its letters 1 high (scenecode::textPieces); the shader scales them. Live mode rounds the room
   /// for pieces and grid entries up, so most edits of the text and its spacing only change values.
   std::string textList(const std::vector<outlinecurve::Piece>& pieces);

   /// \brief this many stored values, two to a table entry, fit the 16 KB of constant tables that every driver draws,
   /// with some room for the scene's other tables.
   static constexpr std::size_t safe_baked_texts = 1800;

   /// \brief stores a text for exported code, as few values as it takes, and returns the number that starts it.
   std::string bakedText(const std::vector<outlinecurve::Piece>& pieces);

   /// \brief stores one closed loop of a letter and returns where it starts; a letter that is there already is used again.
   std::uint32_t bakedLoop(const std::vector<glm::uvec2>& values);

   /// \brief returns the stored texts and the function that measures them.
   std::string bakedTextCode() const;

   /// \brief returns the number that starts a measured ground (HeightGrid::shaderValues).
   std::string groundList(const HeightGrid& ground);

   /// \brief true when a modifier with copies is used, which shaders/copies.glsl and the records' tints are for.
   bool usesCopies() const;

   /// \brief the statements that evaluate an object repeated by calls[at], with @P@ for the point below the modifiers
   /// above it: d over all copies near the point.
   /// \param evaluation a shape's distance with @P@ for the point; empty for a group, whose copies show its members
   std::string copiesLoop(
      const std::vector<NodeCall>& calls,
      std::size_t at,
      const std::string& evaluation,
      const std::vector<GroupMember>& members,
      bool distance_only
   );

   /// \brief the statements that set c to the distance of the one member a copy shows (place.pick).
   std::string pickedMember(const std::vector<GroupMember>& members, const std::string& point);

   /// \brief for Shadertoy: a function that stands for several shapes whose code differs only in numbers.
   struct SharedShape
   {
      std::string step;   //!< the code around the calls, reading its numbers from the rows
      std::string table;  //!< the name of the table with the rows
      similarcode::SharedCode shared;
   };

   /// \brief the code of a shape and of what is done with it, to compare and share (similarcode); nothing for members that
   /// are no plain shapes. step calls the shape as sharedCall() does.
   std::optional<std::string> shareableCode(const GroupMember& member, const std::string& step) const;

   /// \brief how a step calls a shape that may be shared: the table index at follows the usual arguments.
   static std::string sharedCall(const GroupMember& member, const std::string& point);

   /// \brief writes one function and a table for pieces of shareableCode() with the same shape, if they allow it.
   std::optional<SharedShape> shareShapes(const std::vector<std::string>& pieces);

   /// \brief how a member joins the ones before it (groupBody). name ends the names of its variables, call measures it.
   std::string memberStep(const GroupMember& member, const std::string& name, const std::string& call, const std::string& up) const;

   /// \brief returns the number that starts a ball list: its link count, then per link (skeleton::links) the first
   /// end and its radius, the second end and its radius, the bounding sphere, and the first and number of the links
   /// that hang from its second end. Live mode keeps room for
   /// max_skeleton_balls links, so editing the balls only changes values, never the code.
   /// With BallListLayout::WithSurfaces every link's values are followed by its record of how the surface is built
   /// (skeleton::surfaceLinks, values_per_surface_link numbers), for the shape's coordinates entry.
   std::string ballList(const std::vector<SkeletonBall>& balls, int object_id, BallListLayout layout);

   /// \brief true when plain ball lists are stored with every ball once (skeleton::shortLinks). An animated scene keeps
   /// the long form, as animateScene() writes the links of a posed skeleton.
   bool usesShortBallLists() const;

   /// \brief for Shadertoy: stores a ball list with every ball once; returns where it starts.
   std::string shortBallList(const std::vector<SkeletonBall>& balls);

   /// \brief true when upper layers must also show where modifiers moved the surface far from the plain shape: under a cut
   /// (rock) or a pattern relief, or for wear. Other shapes leave them out there, as they always did.
   /// \param parent_calls modifiers of the groups round the object that are worked out with it
   bool movesSurfaceFar(const SceneObject& object, const std::vector<NodeCall>& calls, const std::vector<NodeCall>& parent_calls) const;

   /// \brief returns the library code of every used node type with its entry functions renamed.
   std::string libraryCode() const;

   std::string entryFunctionName(const NodeType& type, const char* entry) const;

   /// \brief renames the entry function definitions and appends the node's parameters to their argument lists.
   /// Helper functions keep their names; node files must give them unique ones.
   std::string renamedCode(const NodeType& type) const;

   /// \brief returns a lift's entry (its lift or coordinates) for one object, calling that object's profile function.
   std::string profileEntryFunction(
      const NodeType& type,
      const char* result,
      const char* entry,
      const std::string& name,
      const std::string& profile_name
   ) const;

   void addError(const SceneObject& object, const std::string& message);

   /// \brief returns the code that lays image layers on surfaces; baked code carries the pictures itself.
   std::string imageCode();

   /// \brief finds a node's type and checks it has the right kind; reports an error otherwise.
   const NodeType* resolve(const SceneObject& object, const NodeInstance& instance, NodeKind kind);

   void markUsed(const NodeType& type) const;

   /// \brief returns the GLSL expression for a slot in P[]: the plain index, or while code for a template is written
   /// (_template_base set) its offset from the template's argument b, so equal code can be shared between objects.
   std::string slotIndex(std::size_t index) const;

   /// \brief returns the GLSL expression for one number: a slot in P[] (Live) or a literal (Baked).
   std::string number(float value);

   std::string vector3(const glm::vec3& value);

   std::string parameterValue(const ParameterSpec& spec, glm::vec3 value);

   /// \brief returns the call arguments of a node. object_id and node ("shape", "operation", "modifier.<index>") say
   /// which animation tracks drive its parameters in animated code.
   NodeCall makeCall(
      const NodeType& type,
      const NodeInstance& instance,
      int object_id = -1,
      const std::string& node = {},
      BallListLayout layout = BallListLayout::Links
   );

   /// \brief the GLSL of a parameter driven by a track's value (a vec3 global).
   static std::string animatedParameter(const ParameterSpec& spec, const std::string& value);

   /// \brief in animated code: the global holding a track's value at the scene time, or nothing when the value is not
   /// animated. The track's function and the global are declared on first use.
   std::optional<std::string> trackValue(int object_id, const std::string& target);

   /// \brief true when animated code moves the object's transform.
   bool transformAnimated(const SceneObject& object) const;

   /// \brief in animated code: the global matrix from the object's parent space to its own space.
   std::string animatedInverse(const SceneObject& object);

   /// \brief returns how an object's turn follows a keyed turn: its own, or that of the first driver of its gear train;
   /// nothing when its turn stands still.
   std::optional<geartrain::TurnLaw> animatedTurn(const SceneObject& object) const;

   /// \brief returns the code for the turn of the first wheel of a train, in degrees: its keys or the time of day.
   std::string firstTurn(int object_id);

   /// \brief returns the law of an object's turn while the animated code runs it, or nothing when it stands still.
   std::optional<geartrain::TurnLaw> runningLaw(const SceneObject& object) const;

   /// \brief returns the code for the turn a law gives, in degrees.
   std::string turnCode(const geartrain::TurnLaw& law);

   /// \brief returns the animated value that winds a spring its driver winds instead of turning, or nothing.
   std::optional<std::string> windValue(int object_id);

   /// \brief in animated code with pose tracks on this object: makes animateScene() pose the skeleton and write its
   /// links over the baked ones from first on, in the order skeleton::links has them.
   void animatePose(const std::vector<SkeletonBall>& balls, int object_id, std::size_t first, std::size_t stride);

   /// \brief animated code: the helpers, the globals the scene reads and animateScene(t), which sets them for a scene
   /// time; empty in other code.
   std::string animationCode() const;

   /// \brief a mat4 GLSL literal.
   static std::string mat4Literal(const glm::mat4& matrix);

   /// \brief returns the expression for the object's local point, given the parent-space point p.
   std::string localPoint(const SceneObject& object);

   /// \brief stores an affine matrix in the live buffer and returns its GLSL expression.
   std::string liveMatrix(const glm::mat4& inverse);

   /// \brief notes the sizes (mm) for which a mask measures the shape around the point: \param arguments of its call.
   void noteShapeSizes(const NodeType& mask, const std::string& arguments);

   /// \brief all sizes noted, or none when a node measures the shape in a way that cannot be told from its code.
   std::vector<std::string> shapeSizes() const;

   /// \brief the code that reads a layer's bump pattern; height, slope and shade name its results
   struct BumpCode
   {
      std::string statements;
      std::string height;  //!< 0..1
      std::string slope;   //!< world vector: how the relief rises, times its strength
      std::string shade;
      bool reads_corners = false;  //!< reads the surface coordinates at the corners around the point, too
   };
   /// \brief what a material layer's nodes read the surface through
   struct LayerSurface
   {
      std::string info;         //!< the name of the layer's SurfaceInfo
      std::string coordinates;  //!< the shape's SurfaceCoordinates with @P@ for a point in the shape's space (see
                                //!< surfaceCoordinatesCode), or no_surface_coordinates
      std::string shape_point;  //!< the point in the shape's space after its modifiers
   };
   /// \brief for Shadertoy: the statements that work out the surface coordinates at the point and at the corners around it.
   static std::string coordinatesAround(const LayerSurface& surface);

   std::optional<BumpCode> bumpStatements(
      const SceneObject& object,
      const MaterialLayer& layer,
      std::size_t index,
      const LayerSurface& surface,
      const glm::mat4& world_to_object
   );
   /// \brief returns the call that works out how the object's shape is built (SurfaceCoordinates) at @P@, a point in the
   /// shape's space after its modifiers, or no_surface_coordinates when the shape does not say. The call writes the
   /// shape's values again, relative to the template being written.
   std::string surfaceCoordinatesCode(const SceneObject& object);
   /// \brief wraps coordinates code in a Surface Map's part fixes (shaders/surface_part_fixes.glsl), in list order.
   std::string partFixesCode(std::string coordinates, const std::vector<SurfacePartFix>& fixes);
   /// \brief true when a node of one of the object's material layers reads info.coordinates, or with_modifiers and the
   /// pattern of one of its modifiers does.
   bool readsSurfaceCoordinates(const SceneObject& object, bool with_modifiers = false) const;
   /// \brief true when the object or anything below it reads info.coordinates.
   bool sceneReadsSurfaceCoordinates(const SceneObject& object) const;
   /// \brief returns ", coordinates" for a SurfaceInfo constructor, or nothing when the scene reads no coordinates.
   std::string coordinatesArgument(const std::string& coordinates) const;
   /// \brief returns shaders/surface.glsl, with the SurfaceInfo of shaders/surface_coordinates.glsl when the scene
   /// reads coordinates.
   std::string surfaceCode() const;
   /// \brief the body of a look for the surface checker: the shape's surface coordinates at q, packed into a Look as
   /// shaders/viewport.glsl reads them (surfaceCheckSample).
   std::string surfaceCheckStatements(const SceneObject& object, const glm::mat4& world_to_object, const std::string& world_to_object_code);

   std::string transformedPoint(const glm::mat4& inverse, const std::string& point);

   /// \brief returns the factor that corrects the distance for the object's scale; nothing when baked and unscaled.
   std::optional<std::string> scaleFactor(const SceneObject& object);

   /// \brief returns the expressions that skip a member while the point is far from its box, or nothing.
   /// Union and subtract give exactly d when the skipped value exceeds |d| plus the blend radius; intersect gets the box
   /// distance, a lower bound that stays above every surface. The pull of modifiers above keeps both away from zero.
   std::optional<std::pair<std::string, std::string>>
   skipExpressions(const SceneObject& child, const NodeType& operation, const CullContext& context);

   /// \brief returns a member's box (lo, hi), the factor to the group's units and the margin, or nothing when it is
   /// never skipped. A member without a measured box gets one that holds everything, so live code keeps its structure
   /// while boxes come and go.
   std::optional<std::array<float, 8>> skipBox(const SceneObject& child, const NodeType& operation, const CullContext& context) const;

   /// \brief returns the object's measured box with some room around it, or nothing when it has none.
   std::optional<std::pair<glm::vec3, glm::vec3>> paddedBox(int id) const;

   /// \brief returns the expression of the distance from the world point to a box, in the units of the group the
   /// context belongs to: a lower bound on the distance to anything inside the box.
   std::string boxDistanceExpression(const glm::vec3& lo, const glm::vec3& hi, const CullContext& context);

   /// \brief returns the expression of the distance to an object's measured box, which its distance should not go
   /// below, or nothing. Modifiers like Twist and Taper shrink the distance so rays never skip the surface; far from the
   /// object that leaves it far below the real one (Twist never reports more than about its height over its angle),
   /// which slows rays down and darkens soft shadows. Outside the box, the box distance is a closer lower bound.
   std::optional<std::string> boxFloor(
      const SceneObject& object,
      const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
      const CullContext& context
   );

   /// \brief returns the statement that keeps a distance at or above the box floor; inside the object the distance is
   /// below zero and the box distance zero, so it stays as it is.
   static std::string raiseToFloor(const std::string& field, const std::string& floor);

   /// \brief returns how members of a group may be skipped, given how the group's parent allows it.
   CullContext memberContext(
      const SceneObject& group,
      const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
      const CullContext& parent
   ) const;

   /// \brief returns a group's children in the order they are combined: scatter fields that are only added come after
   /// objects with heaped ground. A heap needs the true height above the ground, and beside a field only a bound is
   /// known; so the heap rises from the ground below and may bury the field's copies.
   std::vector<const SceneObject*> membersInOrder(const SceneObject& group) const;

   /// \brief collects the visible children of a group that are not left out, emitting their functions on the way.
   std::vector<GroupMember> emitMembers(const SceneObject& group, const CullContext& context);

   /// \brief true when a group of these members always leaves exactly one record of the look: it has no blends, and
   /// each member leaves one.
   static bool leavesOneRecord(const std::vector<GroupMember>& members);

   /// \brief returns the statements that fold a group's members into d; while surface_tracking is set they also fold
   /// the members' shape records (see surface_tracking_code) and leave the group's pick id in surface_id.
   /// \param notes_parts for Shadertoy: writes the distance of every member to heap_parts, for measureWithHeaps()
   std::string groupBody(const std::vector<GroupMember>& members, const std::string& point, const std::string& up, bool notes_parts);

   /// \brief for Shadertoy: measures a member that raises the ground, and the heaps round it, in one loop with a single
   /// call of it. heapsOf() calls it three times, and a driver writes it out for every call.
   std::string measureWithHeaps(const GroupMember& member, const std::string& operand, const std::string& shortening, const std::string& up)
      const;

   /// \brief live code: the statements of a group template that fold its members into d, read from its member table
   /// (see writeMemberTable). @NEXT@ stands for the depth of the members, filled in per copy of the template.
   /// The first member is evaluated in the loop as well: every call site of member_@NEXT@ inlines all the templates
   /// below it, and a second one doubles the scene code at every depth (WebGL 2 compilers give up on it).
   static std::string groupLoop(const std::string& point);

   /// \brief live code: appends a group's member table to P[] and points the group's first two values at it. Per member
   /// (member_values numbers): its template, where its values start, its id, its look template and where that reads,
   /// its operation template and where that reads, flags (1: skipped far from its box, 2: a cut that keeps the look),
   /// the box's low corner, the factor to the group's units, the box's high corner and the margin. Template numbers are
   /// filled in by build().
   void writeMemberTable(std::size_t group_base, const std::vector<GroupMember>& members);

   /// \brief returns the call that starts the heap of a member that raises the ground around it.
   std::string surroundCall(const GroupMember& member, const std::string& operand) const;

   /// \brief returns the statements that measure such a member's heap, next to the point and above it, without its Surface
   /// Noise. \p up is one world millimetre up in the group's space.
   std::string heapsOf(const GroupMember& member, const std::string& operand, const std::string& up) const;

   /// \brief returns the statements that add the heap of one member; \p unit is the scale to the heap's millimetres.
   std::string heapAddition(const GroupMember& member, const std::string& up, const std::string& unit) const;

   /// \brief returns the function that adds the heaps of all members of a heaped group; \p points holds the
   /// statements \p point needs.
   std::string heapsFunction(
      const std::string& name,
      const std::vector<GroupMember>& members,
      const std::string& points,
      const std::string& point,
      const std::string& up,
      const std::string& unit
   ) const;

   /// \brief like groupLoop(), in scenes where ground heaps up around objects. A member that raises the ground is measured
   /// up to three times, through the one call site. A group that \p measures_heaps holds such members, or is heaped itself
   /// and adds a heap for each of its members.
   static std::string heapedGroupLoop(const std::string& point, const std::string& up, const std::string& unit, bool measures_heaps);

   /// \brief returns true when an operation in \p object or below raises the ground around its object.
   bool holdsHeap(const SceneObject& object) const;

   /// \brief returns true when each member of a heaped group gets a heap of its own: they are only added together, and
   /// nothing changes the group as a whole.
   bool collectsHeaps(const SceneObject& group) const;

   /// \brief returns the expression of one world millimetre up in an object's space.
   std::string heapUp(const glm::mat4& world_to_object, const std::string& world_to_object_code);

   /// \brief live code: registers how an operation combines a member and weighs its look, with its values read from
   /// P[] relative to b (the call's arguments were written that way); returns the template's name.
   std::string operationTemplate(const NodeCall& operation);

   /// \brief marks a template's number in code; build() replaces the mark once all templates are known.
   static std::string kindPlaceholder(const std::string& name);

   /// \brief writes the statements that move a point down a modifier stack.
   /// \return levels[n] is the top point, levels[i] the point after call i warped it; adjusts see the point before their warp
   std::vector<std::string> warpChain(
      const std::vector<NodeCall>& calls,
      const char* warp,
      const char* point_type,
      const std::string& top,
      std::string& statements,
      const std::string& prefix = "q"
   ) const;

   /// \brief writes the statements that warp the point p in the parent's space, before the object's transform, and
   /// leave the result in p. Each warp sees the point mirrored onto the positive side of every parent axis the object's
   /// pivot lies below, and the result is mirrored back, so a Mirror copies the object to the other side of the parent's
   /// axis whichever side it was placed on.
   /// \return the points before and after each warp, as warpChain returns them
   std::vector<std::string> parentWarps(const SceneObject& object, const std::vector<NodeCall>& calls, std::string& statements);

   /// \brief returns the statements that let a modifier stack change the distance in variable target.
   /// \param unmoved the statements that put the distance below the whole stack into d, with @P@ for the point; empty
   /// where no modifier may read it again
   std::string adjustChain(
      const std::vector<NodeCall>& calls,
      const char* adjust,
      const std::vector<std::string>& levels,
      const std::string& target,
      const std::string& unmoved = {}
   ) const;

   /// \brief returns the statements that move one side of a shape by the height of a pattern: they read the shape as it
   /// is below modifier number index again, at a shifted point, and join it with the distance in target. Where the
   /// pattern has no side they leave height as it is, and the modifier moves the whole surface.
   std::string oneSidedRelief(
      const std::vector<NodeCall>& calls,
      std::size_t index,
      const std::string& point,
      const std::string& target,
      const std::string& unmoved
   ) const;

   /// \brief emits a profile shape's 2D function: the profile plus the 2D modifiers below the lift.
   /// \return the function's name
   std::string emitProfile(const SceneObject& object, const NodeType& profile, const std::vector<NodeCall>& calls_2d);

   /// \brief emits a lift's entry (its lift or coordinates) for the given profile function.
   /// \return the function's name
   std::string emitProfileEntry(const NodeType& lift, const char* result, const char* entry, const std::string& profile_name);

   /// \brief surfaceCoordinatesCode for a profile shape: its lift says how the solid's surface is built.
   std::string liftCoordinatesCode(const SceneObject& object, const NodeType& profile);

   /// \brief emits the functions of an object and of the objects below it.
   /// \return false when the object is left out (unknown node type, wrong stack); errors say why
   std::optional<ObjectCall> emitObject(const SceneObject& object, const CullContext& parent_context, bool distance_only = false);

   /// \brief adds the functions of a new standard shape (box, sphere, ...) as the editor creates
   /// it, so creating the first one only changes values and does not build a new program.
   void emitStandardShapes();

   /// \brief adds the kept functions of an earlier build and the library nodes they call.
   void addKeptCode();

   /// \brief what of this build the next one keeps: every function that names no sculpt volume or image of this scene.
   KeptCode keptCode() const;

   /// \brief emits the look function of a shape, shared with the shapes whose looks differ only in their values.
   /// \return the look template and where the shape's values for it start in P[]
   std::pair<std::string, std::size_t>
   emitLook(const SceneObject& object, const glm::mat4& world_to_object, const std::string& world_to_object_code, bool is_volume);

   /// \brief declares the 3D texture a sculpted object reads and returns its name; empty (with an error) when it cannot be
   /// read here. Texture units are handed out in the order the objects are emitted (see GeneratedScene::volumes).
   std::string volumeSampler(const SceneObject& object);

   /// \brief for a voxel object with paint or a mask: declares its colour texture and returns the GLSL statements that tint `look`
   /// with it; nothing otherwise.
   std::string surfaceColorStatements(const SceneObject& object, const std::string& point);

   /// \brief the code of the object's turn as a mat3 (its world-to-object matrix without the move).
   std::string objectTurnCode(const glm::mat4& world_to_object);
   /// \brief true when a Surface Map of the object picks its sides by the surface's direction (Box (by surface)).
   bool readsShapeNormal(const SceneObject& object) const;
   /// \brief the statement that sets surface_shape_normal for such a map, or nothing.
   std::string shapeNormalStatement(const SceneObject& object, const glm::mat4& world_to_object, const std::string& world_to_object_code);
   /// \brief GLSL statements that leave the shape's look in `look`, from its material layers bottom to top.
   /// The object, follow-modifiers and world infos differ only in their local point; each is declared when a layer uses it.
   std::string lookStatements(
      const SceneObject& object,
      const std::string& warped_point,
      const glm::mat4& world_to_object,
      const std::string& world_to_object_code
   );

   const ParameterSpec amount_spec{.name = "amount", .type = ParameterType::Float, .unit = ParameterUnit::Scalar};

   const NodeLibrary& _library;
   ParameterBinding _binding;
   ShaderForm _form = ShaderForm::Isoform;
   bool _one_record = false;  //!< see writeOneRecord()
   bool _shows_one_look = false;
   bool _tables = false;             //!< live code whose groups read their members from tables (GroupLayout::Tables)
   bool _standard_shapes = false;    //!< the code also holds the standard shapes (GroupLayout::Editing)
   const KeptCode* _kept = nullptr;  //!< functions of an earlier build to keep, see keep()
   bool _surface_check = false;      //!< looks return surface coordinates for the surface checker, see showSurfaceCheck()
   const ObjectBoundsMap* _bounds = nullptr;
   const Scene* _scene = nullptr;                             //!< the scene being built
   std::vector<std::string> _shape_sizes;                     //!< for Shadertoy: literals, see noteShapeSizes()
   std::set<std::size_t> _noted_sizes;                        //!< of the look that is being written
   std::map<std::string, std::set<std::size_t>> _look_sizes;  //!< by look function: indices into _shape_sizes
   bool _shape_sizes_known = true;
   const Animation* _animation = nullptr;                         //!< animated code only: the tracks that drive it
   std::map<std::pair<int, std::string>, std::size_t> _track_of;  //!< (object id, target) -> track index
   std::set<std::size_t> _declared_tracks;
   std::set<int> _declared_matrices;
   std::set<int> _declared_scales;
   std::string _animation_functions;  //!< one function per used track: its value at a scene time
   std::string _animation_globals;    //!< the values animateScene() sets and the scene reads
   std::string _animate_tracks;       //!< animateScene(): the track values first
   std::string _animate_derived;      //!< then the matrices, scales and poses built from them
   bool _ticks = false;               //!< animated code only: a train ticks through an escapement
   bool _follows_clock = false;       //!< animated code only: something turns with the time of day
   bool _animated_point_lists = false;
   bool _animated_lights = false;      //!< animated code: animateScene() calls animateLights()
   std::string _world_to_parent_code;  //!< animated code inside a moving group: _world_to_parent as GLSL, else empty
   // filled lazily while names are handed out, also from const code paths; argument order must not matter
   mutable std::map<std::string, const NodeType*> _used_types;  //!< sorted by id, so the code order depends on structure only
   mutable std::map<std::string, std::string> _tokens;          //!< node id -> identifier token in function names
   mutable std::set<std::string> _taken_tokens;
   std::string _objects_code;
   std::optional<std::size_t> _template_base;  //!< while a template is written: its first slot in P[] (see slotIndex)
   enum Template
   {
      Profile,
      Lift,
      Shape,
      Look,
      Transmission,  //!< keyed by the name of its look
      TemplateCount
   };
   std::array<std::map<std::string, std::string>, TemplateCount> _definitions;  //!< per kind, in the order they need: name -> code
   std::map<std::string, std::string> _group_templates;                         //!< live code: name -> code with @DEPTH@ and @NEXT@
   std::map<std::string, std::pair<std::string, std::string>> _operations;      //!< live code: name -> combine and weight
   std::map<std::string, std::string> _surrounds;                  //!< live code: name -> surround, of those that heap up the ground
   std::vector<std::pair<std::size_t, std::string>> _kind_fixups;  //!< slots in P[] that hold a template's number
   bool _has_heaps = false;                                        //!< an operation raises the ground around its object
   std::set<int> _collecting_groups;                               //!< heaped groups whose members each get a heap of their own
   int _depth = 0;                                                 //!< nesting depth of the group being emitted; the root is 0
   int _deepest_group = 0;                                         //!< the deepest depth a group sits at
   glm::mat4 _world_to_parent{1.0f};  //!< while emitting a group's members: from the scene to the group's own space
   std::vector<float> _parameters;
   std::vector<float> _baked_points;      //!< Baked mode: the point lists, written as a constant array
   std::vector<glm::uvec2> _baked_texts;  //!< Baked mode: the texts, see shaders/textdistance_baked.glsl
   bool _uses_point_lists = false;
   bool _uses_ball_lists = false;
   std::map<int, std::size_t> _heap_parts;  //!< for Shadertoy: how many members each group of _collecting_groups has
   LayerTable _layers;                      //!< for Shadertoy: the upper layers of its materials
   std::vector<glm::vec4> _outline_rows;    //!< for Shadertoy: the outlines, see shaders/pointlistpieces.glsl
   std::vector<glm::vec4> _ball_rows;       //!< for Shadertoy: the ball lists stored with every ball once (shortBallList)
   std::vector<std::shared_ptr<const std::string>> _images;
   std::vector<std::string> _image_names;
   bool _uses_coordinates = false;  //!< a material, mask or pattern reads info.coordinates: SurfaceInfo carries them
   bool _uses_part_fixes = false;   //!< a Surface Map fixes parts by hand: surfaceFixPart() is written
   bool _below_copies = false;      //!< while members are emitted: a group above repeats them at places of their own
   bool _uses_bump = false;         //!< a material layer has a bump: the code defines SCENE_HAS_BUMP
   bool _uses_decals = false;       //!< an image layer is laid out by surface coordinates: decalImage() is written
   bool _images_left_out = false;   //!< an image layer was dropped, so the code still needs imageLook
   std::vector<std::string> _errors;
   std::vector<std::string> _warnings;
   std::vector<SculptSurfaceColors> _surface_colors;
   std::string _volume_declarations;  //!< the samplers of the sculpted objects, placed before the objects' functions
   std::vector<int> _volume_ids;
   std::vector<std::shared_ptr<const VoxelVolume>> _volumes;
};

}  // namespace scenecode

#endif  // SCENECODEBUILDER_H
