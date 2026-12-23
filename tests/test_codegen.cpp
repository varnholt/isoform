#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"
#include "core/stackrules.h"

namespace
{
constexpr auto root_id = 0;
constexpr auto dump_folder_variable = "SHADER_DUMP_DIR";  // tools/check_glsl.py sets it to compile the generated code

constexpr auto square_profile = R"(// @node test_square
// @param size float length 10 min=0
float sdf2d(vec2 p)
{
   vec2 d = abs(p) - 0.5 * size;
   return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}
)";

constexpr auto grow_2d = R"(// @node test_grow
// @param amount float length 1
float adjust2d(float d, vec2 p)
{
   return d - amount;
}
)";

constexpr auto shift_2d = R"(// @node test_shift
// @param offset vec2 length 1 2
vec2 warp2d(vec2 p)
{
   return p - offset;
}
)";

constexpr auto slab_lift = R"(// @node test_slab
// @param height float length 4 min=0
float halfHeight(float h)
{
   return 0.5 * h;
}
float lift(vec3 p)
{
   vec2 w = vec2(profile(p.xy), abs(p.z) - halfHeight(height));
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
)";

NodeLibrary testLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   std::string error;
   library.add(*parseNodeType(square_profile, NodeKind::Profile, "test_square", error));
   library.add(*parseNodeType(grow_2d, NodeKind::Modifier, "test_grow", error));
   library.add(*parseNodeType(shift_2d, NodeKind::Modifier, "test_shift", error));
   library.add(*parseNodeType(slab_lift, NodeKind::Modifier, "test_slab", error));
   return library;
}

int addObject(Scene& scene, SceneObject object, int parent_id = root_id)
{
   return scene.insert(std::move(object), parent_id, static_cast<int>(scene.find(parent_id)->children.size()));
}

SceneObject profileShape(Scene& scene, const NodeLibrary& library)
{
   auto shape = scene.makeShape(*library.find("test_square"), *library.find("union"));
   shape.modifiers.push_back(NodeInstance::fromType(*library.find("test_shift")));
   shape.modifiers.push_back(NodeInstance::fromType(*library.find("test_grow")));
   shape.modifiers.push_back(NodeInstance::fromType(*library.find("test_slab")));
   shape.modifiers.push_back(NodeInstance::fromType(*library.find("twist")));
   return shape;
}

bool contains(const std::string& text, const std::string& part)
{
   return text.find(part) != std::string::npos;
}

// a shape is computed by a function it may share with shapes built alike, which gets the shape's id as last argument
bool callsShape(const std::string& code, int id)
{
   return contains(code, ", " + std::to_string(id) + ")");
}

void dumpForValidation(const std::string& file_name, const std::string& text)
{
   const auto* folder = std::getenv(dump_folder_variable);
   if (folder == nullptr)
   {
      return;
   }
   std::filesystem::create_directories(folder);
   std::ofstream(std::filesystem::path(folder) / file_name) << text << "\n" << embeddedText("shaders/shading.glsl");
}

/// \brief a group with a far-away subtracted cutter and an intersected one without a box, plus a twisted group whose
/// members must not be skipped.
Scene cullingScene(const NodeLibrary& library, ObjectBoundsMap& bounds)
{
   Scene scene;
   const auto group = addObject(scene, scene.makeGroup("parts", *library.find("union")));
   const auto base = addObject(scene, scene.makeShape(*library.find("box"), *library.find("union")), group);
   const auto cut = addObject(scene, scene.makeShape(*library.find("sphere"), *library.find("subtract_smooth")), group);
   addObject(scene, scene.makeShape(*library.find("sphere"), *library.find("intersect")), group);
   auto twisted = scene.makeGroup("twisted", *library.find("union"));
   twisted.modifiers.push_back(NodeInstance::fromType(*library.find("twist")));
   const auto twisted_id = addObject(scene, twisted);
   addObject(scene, scene.makeShape(*library.find("box"), *library.find("union")), twisted_id);
   const auto inner = addObject(scene, scene.makeShape(*library.find("torus"), *library.find("union")), twisted_id);

   bounds[base] = Bounds{glm::vec3(-10.0f), glm::vec3(10.0f)};
   bounds[cut] = Bounds{glm::vec3(100.0f), glm::vec3(110.0f)};
   bounds[inner] = Bounds{glm::vec3(-5.0f), glm::vec3(5.0f)};
   return scene;
}
}  // namespace

TEST_CASE(stackRulesSplitProfileStacksAtTheLift)
{
   const auto library = testLibrary();
   Scene scene;
   const auto shape = profileShape(scene, library);

   CHECK(spaceAt(shape, library, 0) == StackSpace::Profile2d);
   CHECK(spaceAt(shape, library, 2) == StackSpace::Profile2d);
   CHECK(spaceAt(shape, library, 3) == StackSpace::Solid3d);
   CHECK(stackProblem(shape, library).empty());

   CHECK(canInsertModifier(shape, library, *library.find("test_grow"), 1));
   CHECK(!canInsertModifier(shape, library, *library.find("test_grow"), 4));
   CHECK(canInsertModifier(shape, library, *library.find("twist"), 4));
   CHECK(!canInsertModifier(shape, library, *library.find("twist"), 0));
   CHECK(!canInsertModifier(shape, library, *library.find("test_slab"), 4));

   auto without_lift = shape;
   without_lift.modifiers.erase(without_lift.modifiers.begin() + 2);
   CHECK(!stackProblem(without_lift, library).empty());

   auto lift_off = shape;
   lift_off.modifiers[2].enabled = false;
   CHECK(!stackProblem(lift_off, library).empty());

   auto box = scene.makeShape(*library.find("box"), *library.find("union"));
   CHECK(spaceAt(box, library, 0) == StackSpace::Solid3d);
   CHECK(!canInsertModifier(box, library, *library.find("test_slab"), 0));
   CHECK(!canInsertModifier(box, library, *library.find("test_grow"), 0));
   box.modifiers.push_back(NodeInstance::fromType(*library.find("test_grow")));
   CHECK(!stackProblem(box, library).empty());
}

TEST_CASE(profilesBecomeSolidsThroughTheirLift)
{
   const auto library = testLibrary();
   Scene scene;
   const auto id = addObject(scene, profileShape(scene, library));
   const auto name = std::to_string(id);
   const auto live = generateSceneCode(scene, library, ParameterBinding::Live);
   const auto baked = generateSceneCode(scene, library, ParameterBinding::Baked);

   CHECK(live.errors.empty());
   CHECK(contains(baked.code, "float prof_test_square_sdf2d(vec2 p, float size)"));
   CHECK(contains(baked.code, "vec2 mod_test_shift_warp2d(vec2 p, vec2 offset)"));
   CHECK(callsShape(baked.code, id));
   CHECK(contains(baked.code, "(int b, vec2 p)"));
   CHECK(contains(baked.code, "(vec3 p, float height, int b)"));
   CHECK(contains(baked.code, "(b, p.xy)"));
   CHECK(contains(baked.code, "float halfHeight(float h)"));
   CHECK(!contains(baked.code, "float lift(vec3 p)"));
   CHECK(contains(baked.code, "mod_twist_warp("));
   dumpForValidation("profile_live.frag", live.code);
   dumpForValidation("profile_baked.frag", baked.code);

   // a second profile shape gets its own profile and lift; the lift's helper stays once
   addObject(scene, profileShape(scene, library));
   const auto two = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(two.errors.empty());
   CHECK(two.code.find("float halfHeight(") == two.code.rfind("float halfHeight("));

   // without its lift the shape is left out with a plain message
   scene.find(id)->modifiers.erase(scene.find(id)->modifiers.begin() + 2);
   const auto broken = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(broken.errors.size() == 1);
   CHECK(!contains(broken.code, "float obj_" + name + "("));
}

TEST_CASE(culledCodeKeepsItsStructureAndCompiles)
{
   const auto library = testLibrary();
   ObjectBoundsMap bounds;
   const auto scene = cullingScene(library, bounds);

   const auto live = generateSceneCode(scene, library, ParameterBinding::Live, &bounds);
   const auto baked = generateSceneCode(scene, library, ParameterBinding::Baked, &bounds);
   CHECK(live.errors.empty());
   CHECK(baked.errors.empty());
   CHECK(contains(live.code, "world_point = p;"));
   CHECK(contains(live.code, "boxDistance(world_point"));
   CHECK(contains(baked.code, "boxDistance(world_point"));

   // live code does not change when boxes come and go, so measuring never forces a recompile
   ObjectBoundsMap none;
   const auto live_unmeasured = generateSceneCode(scene, library, ParameterBinding::Live, &none);
   CHECK(live_unmeasured.code == live.code);
   CHECK(live_unmeasured.parameters != live.parameters);

   // members below a twist stay unskipped: the twist bends space, so world boxes say nothing there
   const auto twisted_member = scene.root().children[1].children[1].id;
   CHECK(!contains(live.code, "float b" + std::to_string(twisted_member) + " "));

   const auto plain = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(!contains(plain.code, "world_point"));
   dumpForValidation("culling_live.frag", live.code);
   dumpForValidation("culling_baked.frag", baked.code);
}

TEST_CASE(objectCodeHoldsOneObjectWhereItSits)
{
   const auto library = testLibrary();
   ObjectBoundsMap bounds;
   const auto scene = cullingScene(library, bounds);
   const auto& twisted = scene.root().children[1];
   const auto inner = twisted.children[1].id;
   const auto sibling = twisted.children[0].id;

   const auto code = generateObjectCode(scene, library, inner);
   CHECK(code.errors.empty());
   CHECK(callsShape(code.code, inner));
   CHECK(contains(code.code, "mod_twist_warp("));
   CHECK(!callsShape(code.code, sibling));
   CHECK(!contains(code.code, "prim_box_sdf"));
   dumpForValidation("object_live.frag", code.code);

   CHECK(!generateObjectCode(scene, library, 12345).errors.empty());
}

TEST_CASE(voxelObjectsAreLeftOutForNow)
{
   const auto library = testLibrary();
   Scene scene;
   addObject(scene, scene.makeShape(*library.find("box"), *library.find("union")));
   auto voxels = scene.makeShape(*library.find("sphere"), *library.find("union"));
   voxels.kind = SceneObject::Kind::Volume;
   const auto id = addObject(scene, voxels);
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(generated.errors.size() == 1);
   CHECK(!contains(generated.code, "obj_" + std::to_string(id) + "("));
}
