#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"
#include "core/shadertoyexport.h"

namespace
{
constexpr auto root_id = 0;
constexpr auto dump_folder_variable = "SHADER_DUMP_DIR";  // tools/check_glsl.py sets it to compile the generated code

NodeLibrary embeddedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}

/// \brief adds a shape of a library primitive to the root, combined by an operation; returns its id.
int addShape(Scene& scene, const NodeLibrary& library, const std::string& primitive, const std::string& operation)
{
   return scene.insert(
      scene.makeShape(*library.find(primitive), *library.find(operation)), root_id, static_cast<int>(scene.root().children.size())
   );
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

bool bracketsBalanced(const std::string& code)
{
   auto braces = 0;
   auto parentheses = 0;
   for (const auto c : code)
   {
      braces += (c == '{') ? 1 : ((c == '}') ? -1 : 0);
      parentheses += (c == '(') ? 1 : ((c == ')') ? -1 : 0);
      if ((braces < 0) || (parentheses < 0))
      {
         return false;
      }
   }
   return (braces == 0) && (parentheses == 0);
}

/// \brief a scene that uses every node of the library: every primitive, every operation and every modifier.
Scene sceneWithEveryNode(const NodeLibrary& library)
{
   Scene scene;
   const auto primitives = library.ofKind(NodeKind::Primitive);
   const auto operations = library.ofKind(NodeKind::Operation);
   const auto groups_needed = (operations.size() + primitives.size() - 1) / primitives.size();
   auto operation_index = 0u;
   for (auto group_index = 0u; group_index <= groups_needed; ++group_index)
   {
      const auto group_id = scene.insert(scene.makeGroup("group", *library.find("union")), root_id, static_cast<int>(group_index));
      for (const auto* primitive : primitives)
      {
         auto shape = scene.makeShape(*primitive, *operations[operation_index % operations.size()]);
         ++operation_index;
         shape.transform.position = {1.0f, 2.0f, 3.0f};
         shape.transform.rotation_degrees = {10.0f, 20.0f, 30.0f};
         shape.transform.scale = {1.0f, 2.0f, 0.5f};
         scene.insert(shape, group_id, static_cast<int>(scene.find(group_id)->children.size()));
      }
   }
   auto* first_shape = &scene.root().children.front().children.front();
   std::vector<const NodeType*> lifts;
   std::vector<NodeInstance> profile_modifiers;
   for (const auto* modifier : library.ofKind(NodeKind::Modifier))
   {
      if (modifier->isLift())
      {
         lifts.push_back(modifier);
         continue;
      }
      if (modifier->isProfileModifier())
      {
         profile_modifiers.push_back(NodeInstance::fromType(*modifier));
      }
      if (modifier->has_warp || modifier->has_adjust)
      {
         first_shape->modifiers.push_back(NodeInstance::fromType(*modifier));
      }
   }

   // every profile becomes a solid through one of the lifts, with every 2D modifier below it
   const auto profiles = library.ofKind(NodeKind::Profile);
   const auto profile_group = scene.insert(scene.makeGroup("profiles", *library.find("union")), root_id, 0);
   for (auto i = 0u; i < std::max(profiles.size(), lifts.size()); ++i)
   {
      if (profiles.empty() || lifts.empty())
      {
         break;
      }
      auto shape = scene.makeShape(*profiles[i % profiles.size()], *library.find("union"));
      shape.modifiers = profile_modifiers;
      shape.modifiers.push_back(NodeInstance::fromType(*lifts[i % lifts.size()]));
      scene.insert(shape, profile_group, static_cast<int>(i));
   }
   scene.root().children.front().modifiers.push_back(NodeInstance::fromType(*library.find("twist")));

   // every material and mask as a layer on the warped shape, laid out in each space in turn
   constexpr MaterialSpace spaces[] = {MaterialSpace::Object, MaterialSpace::FollowModifiers, MaterialSpace::World};
   const auto masks = library.ofKind(NodeKind::Mask);
   const auto materials = library.ofKind(NodeKind::Material);
   first_shape = &scene.root().children.front().children.front();
   first_shape->material.clear();
   for (auto i = 0u; i < std::max(materials.size(), masks.size()); ++i)
   {
      MaterialLayer layer;
      layer.look = NodeInstance::fromType(*materials[i % materials.size()]);
      if ((i > 0) && !masks.empty())
      {
         layer.mask = NodeInstance::fromType(*masks[i % masks.size()]);
      }
      layer.space = spaces[i % std::size(spaces)];
      first_shape->material.push_back(layer);
   }
   return scene;
}

/// \brief writes generated code for tools/check_glsl.py when it asks for it.
void dumpForValidation(const std::string& file_name, const std::string& text)
{
   const auto* folder = std::getenv(dump_folder_variable);
   if (folder == nullptr)
   {
      return;
   }
   std::filesystem::create_directories(folder);
   std::ofstream(std::filesystem::path(folder) / file_name) << text;
}
}  // namespace

TEST_CASE(shaderGeneratorLiveValueChangesKeepTheCode)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto id = addShape(scene, library, "box", "union");
   scene.find(id)->modifiers.push_back(NodeInstance::fromType(*library.find("twist")));
   scene.find(id)->material = {basicMaterial(library, glm::vec3(0.5f), 0.5f, 0.0f)};
   const auto before = generateSceneCode(scene, library, ParameterBinding::Live);

   auto* box = scene.find(id);
   box->shape.values[0] = {30.0f, 5.0f, 2.0f};
   box->modifiers[0].values[0].x = 180.0f;
   box->transform.position = {4.0f, 5.0f, 6.0f};
   box->transform.scale = {2.0f, 2.0f, 3.0f};
   box->material[0].look.values[0] = {1.0f, 0.0f, 0.0f};
   const auto after = generateSceneCode(scene, library, ParameterBinding::Live);

   CHECK(before.errors.empty());
   CHECK(before.code == after.code);
   CHECK(before.parameters.size() == after.parameters.size());
   CHECK(before.parameters != after.parameters);
   CHECK(contains(before.code, "P["));
}

TEST_CASE(shaderGeneratorStructureChangesChangeTheCode)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto id = addShape(scene, library, "box", "union");
   const auto plain = generateSceneCode(scene, library, ParameterBinding::Live);

   scene.find(id)->modifiers.push_back(NodeInstance::fromType(*library.find("shell")));
   const auto with_modifier = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(plain.code != with_modifier.code);

   const auto second = addShape(scene, library, "sphere", "subtract");
   const auto with_cut = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(with_modifier.code != with_cut.code);

   scene.find(second)->operation = NodeInstance::fromType(*library.find("subtract_smooth"));
   const auto with_smooth_cut = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(with_cut.code != with_smooth_cut.code);
}

TEST_CASE(shaderGeneratorRenamesEntryFunctionsAndPassesParameters)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto id = addShape(scene, library, "box", "union");
   addShape(scene, library, "sphere", "union_smooth");
   scene.find(id)->modifiers.push_back(NodeInstance::fromType(*library.find("twist")));
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Baked);

   CHECK(contains(generated.code, "float prim_box_sdf(vec3 p, float box_length, float width, float height)"));
   CHECK(contains(generated.code, "vec3 mod_twist_warp(vec3 p, float angle, float height)"));
   CHECK(contains(generated.code, "float mod_twist_adjust(float d, vec3 p, float angle, float height)"));
   CHECK(contains(generated.code, "float op_union_smooth_combine(float a, float b, float radius)"));
   CHECK(contains(generated.code, "float op_union_smooth_weight(float a, float b, float radius)"));
   CHECK(!contains(generated.code, "float sdf("));
   CHECK(contains(generated.code, "float map(vec3 p)"));
   CHECK(contains(generated.code, "Surface mapSurface(vec3 p)"));
}

TEST_CASE(shaderGeneratorConvertsAnglesToRadians)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto id = addShape(scene, library, "box", "union");
   auto twist = NodeInstance::fromType(*library.find("twist"));
   twist.values[0].x = 90.0f;
   scene.find(id)->modifiers.push_back(twist);
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(contains(generated.code, "1.570796"));
   CHECK(!contains(generated.code, ", 90.0"));
}

TEST_CASE(shaderGeneratorBakedHasNoParameterBuffer)
{
   const auto library = embeddedLibrary();
   const auto scene = sceneWithEveryNode(library);
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(!contains(generated.code, "P["));
   CHECK(!contains(generated.code, "buffer"));
   CHECK(generated.parameters.empty());
}

TEST_CASE(shaderGeneratorSkipsHiddenObjectsAndDisabledModifiers)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto shown = addShape(scene, library, "box", "union");
   const auto hidden = addShape(scene, library, "sphere", "union");
   scene.find(hidden)->visible = false;
   auto ripple = NodeInstance::fromType(*library.find("ripple"));
   ripple.enabled = false;
   scene.find(shown)->modifiers.push_back(ripple);
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Baked);

   CHECK(generated.errors.empty());
   CHECK(callsShape(generated.code, shown));
   CHECK(!callsShape(generated.code, hidden));
   CHECK(!contains(generated.code, "prim_sphere_sdf"));
   CHECK(!contains(generated.code, "mod_ripple_adjust"));
}

TEST_CASE(shaderGeneratorReportsUnknownNodeTypes)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto good = addShape(scene, library, "box", "union");
   const auto bad_shape = addShape(scene, library, "sphere", "union");
   const auto bad_modifier = addShape(scene, library, "torus", "union");
   scene.find(bad_shape)->shape.type_id = "no_such_primitive";
   NodeInstance unknown_modifier;
   unknown_modifier.type_id = "no_such_modifier";
   scene.find(bad_modifier)->modifiers.push_back(unknown_modifier);
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Live);

   CHECK(generated.errors.size() == 2);
   CHECK(callsShape(generated.code, good));
   CHECK(!callsShape(generated.code, bad_shape));
   CHECK(!callsShape(generated.code, bad_modifier));
}

TEST_CASE(shaderGeneratorHandlesEmptyScenesAndGroups)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto empty = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(empty.errors.empty());
   CHECK(contains(empty.code, "1e9"));
   CHECK(contains(empty.code, "-1.0)"));
   CHECK(bracketsBalanced(empty.code));

   scene.insert(scene.makeGroup("empty", *library.find("union")), root_id, 0);
   for (const auto binding : {ParameterBinding::Live, ParameterBinding::Baked})
   {
      const auto generated = generateSceneCode(scene, library, binding);
      CHECK(generated.errors.empty());
      CHECK(bracketsBalanced(generated.code));
   }
}

TEST_CASE(shaderGeneratorKeepsTheCodeWhenPartsOfAKnownKindComeAndGo)
{
   // the editor then only uploads new values instead of building a new viewport program, which can take seconds
   const auto library = embeddedLibrary();
   Scene scene;
   addShape(scene, library, "box", "union");
   addShape(scene, library, "sphere", "subtract");
   const auto group = scene.insert(scene.makeGroup("parts", *library.find("union")), root_id, 0);
   scene.insert(scene.makeShape(*library.find("box"), *library.find("union")), group, 0);
   const auto before = generateSceneCode(scene, library, ParameterBinding::Live);

   const auto added = scene.insert(scene.makeShape(*library.find("box"), *library.find("union")), root_id, 1);
   const auto with_box = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(with_box.errors.empty());
   CHECK(with_box.code == before.code);
   CHECK(with_box.parameters != before.parameters);

   scene.find(added)->transform.position = glm::vec3(5.0f, 0.0f, 0.0f);
   scene.insert(scene.makeShape(*library.find("sphere"), *library.find("subtract")), group, 1);
   CHECK(generateSceneCode(scene, library, ParameterBinding::Live).code == before.code);

   // a kind of part the scene did not have yet needs code of its own
   addShape(scene, library, "capsule", "union");
   CHECK(generateSceneCode(scene, library, ParameterBinding::Live).code != before.code);

   // except for the standard shapes while editing: they are there before the first one is created
   const auto editing = generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing);
   addShape(scene, library, "torus", "union");
   CHECK(generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing).code == editing.code);
}

TEST_CASE(shaderGeneratorCoversTheWholeLibrary)
{
   const auto library = embeddedLibrary();
   const auto scene = sceneWithEveryNode(library);
   const auto live = generateSceneCode(scene, library, ParameterBinding::Live);
   const auto baked = generateSceneCode(scene, library, ParameterBinding::Baked);

   CHECK(live.errors.empty());
   CHECK(baked.errors.empty());
   CHECK(bracketsBalanced(live.code));
   CHECK(bracketsBalanced(baked.code));
   for (const auto* type : library.ofKind(NodeKind::Primitive))
   {
      CHECK(contains(baked.code, "prim_" + type->id + "_sdf("));
   }
   for (const auto* type : library.ofKind(NodeKind::Operation))
   {
      CHECK(contains(baked.code, "op_" + type->id + "_combine("));
   }
   for (const auto* type : library.ofKind(NodeKind::Modifier))
   {
      CHECK(contains(baked.code, "mod_" + type->id + "_") || (type->isLift() && contains(baked.code, "float lift_")));
   }
   for (const auto* type : library.ofKind(NodeKind::Profile))
   {
      CHECK(contains(baked.code, "prof_" + type->id + "_sdf2d("));
   }

   const auto shading = embeddedText("shaders/shading.glsl");
   dumpForValidation("viewport_live.frag", live.code + "\n" + shading);
   dumpForValidation("viewport_baked.frag", baked.code + "\n" + shading);
}

TEST_CASE(shadertoyExportIsCompleteAndSelfContained)
{
   const auto library = embeddedLibrary();
   const auto scene = sceneWithEveryNode(library);
   ShadertoyOptions options;
   options.antialiasing = 2;
   options.auto_rotate = true;
   const auto text = exportShadertoy(scene, library, options);

   CHECK(contains(text, "void mainImage(out vec4 fragColor, in vec2 fragCoord)"));
   CHECK(contains(text, "float raymarch("));
   CHECK(contains(text, "millimetres"));
   CHECK(!contains(text, "P["));
   CHECK(!contains(text, "#version"));
   CHECK(!contains(text, "buffer"));
   CHECK(bracketsBalanced(text));
   dumpForValidation("shadertoy.glsl", text);

   const Scene empty;
   const auto empty_text = exportShadertoy(empty, library, ShadertoyOptions{});
   CHECK(contains(empty_text, "void mainImage("));
   dumpForValidation("shadertoy_empty.glsl", empty_text);
}
