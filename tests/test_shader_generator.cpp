#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/animation.h"
#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"
#include "core/shadertoyexport.h"
#include "shadertesthelpers.h"

namespace
{
constexpr auto root_id = 0;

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

   // every material, mask and bump pattern as a layer on the warped shape, laid out in each space in turn
   constexpr MaterialSpace spaces[] = {
      MaterialSpace::Object, MaterialSpace::FollowModifiers, MaterialSpace::World, MaterialSpace::AlongSurface
   };
   const auto masks = library.ofKind(NodeKind::Mask);
   const auto patterns = library.ofKind(NodeKind::Pattern);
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
      if (!patterns.empty())
      {
         layer.bump.pattern = NodeInstance::fromType(*patterns[i % patterns.size()]);
      }
      first_shape->material.push_back(layer);
   }
   return scene;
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

TEST_CASE(skyIsOnlyInTheCodeWhileItIsOnAndItsValuesStayLive)
{
   const auto library = embeddedLibrary();
   Scene scene;
   addShape(scene, library, "sphere", "union");
   CHECK(!contains(generateSceneCode(scene, library, ParameterBinding::Live).code, "SCENE_HAS_SKY"));
   scene.picture.sky.enabled = true;
   scene.picture.sky.brightness = 1.25f;
   const auto noon = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(contains(noon.code, "SCENE_HAS_SKY") && bracketsBalanced(noon.code));
   // the shader finds the sky's fifteen values right behind the lights, of which the sun is the only one here
   const auto first = static_cast<std::size_t>(noon.parameters.at(1)) + 16;
   CHECK((noon.parameters.size() == first + 15) && (noon.parameters.at(first + 6) == 1.25f));
   dumpForValidation("sky_live.frag", noon.code + "\n" + embeddedText("shaders/shading.glsl"));
   const auto baked = generateSceneCode(scene, library, ParameterBinding::Baked);
   dumpForValidation("sky_baked.frag", baked.code + "\n" + embeddedText("shaders/shading.glsl"));
   dumpForValidation("sky_shadertoy.glsl", exportShadertoy(scene, library, ShadertoyOptions{}));
   scene.picture.sky.horizon_clouds = 0.5f;
   dumpForValidation("sky_horizon_clouds_shadertoy.glsl", exportShadertoy(scene, library, ShadertoyOptions{}));
   scene.picture.sky.sun_height_degrees = 5.0f;
   const auto evening = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK((evening.code == noon.code) && (evening.parameters != noon.parameters));
   // low sunlight is dimmer and redder
   const auto low = sky::sunlight(scene.picture.sky);
   scene.picture.sky.sun_height_degrees = 60.0f;
   const auto high = sky::sunlight(scene.picture.sky);
   CHECK((low.x < high.x) && (low.z / low.x < high.z / high.x));
}

TEST_CASE(waterIsOnlyInTheCodeWhileItIsOnAndItsValuesStayLive)
{
   const auto library = embeddedLibrary();
   Scene scene;
   addShape(scene, library, "sphere", "union");
   const auto dry = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(!contains(dry.code, "SCENE_HAS_WATER"));
   scene.picture.water.enabled = true;
   const auto renderer = "\n" + embeddedText("shaders/shading.glsl");
   const auto low = generateSceneCode(scene, library, ParameterBinding::Live);
   dumpForValidation("water_live.frag", low.code + renderer);
   scene.picture.water.level = 7.0f;
   const auto high = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK((high.code == low.code) && (high.parameters != low.parameters));
   scene.picture.sky.enabled = true;
   dumpForValidation("water_sky_live.frag", generateSceneCode(scene, library, ParameterBinding::Live).code + renderer);
   dumpForValidation("water_sky_baked.frag", generateSceneCode(scene, library, ParameterBinding::Baked).code + renderer);
   dumpForValidation("water_shadertoy.glsl", exportShadertoy(scene, library, ShadertoyOptions{}));
   scene.picture.water.wave_stretch = 4.0f;
   scene.picture.water.breaker_height = 30.0f;
   scene.picture.water.deep_depth = 900.0f;
   const auto surf = generateSceneCode(scene, library, ParameterBinding::Live);
   dumpForValidation("surf_live.frag", surf.code + renderer);
   dumpForValidation("surf_shadertoy.glsl", exportShadertoy(scene, library, ShadertoyOptions{}));
   scene.picture.water.breaker_distance = 800.0f;
   const auto nearer = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK((nearer.code == surf.code) && (nearer.parameters != surf.parameters));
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

TEST_CASE(shaderGeneratorLeavesOutHiddenObjectsDisabledModifiersAndUnknownNodes)
{
   // what is left out must not reach the shader at all: the code equals that of the scene without it
   const auto library = embeddedLibrary();
   Scene scene;
   const auto shown = addShape(scene, library, "box", "union");
   const auto plain = generateSceneCode(scene, library, ParameterBinding::Live);

   const auto hidden = addShape(scene, library, "sphere", "union");
   scene.find(hidden)->visible = false;
   auto ripple = NodeInstance::fromType(*library.find("ripple"));
   ripple.enabled = false;
   scene.find(shown)->modifiers.push_back(ripple);
   const auto without_hidden = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(without_hidden.errors.empty());
   CHECK(without_hidden.code == plain.code);
   CHECK(without_hidden.parameters == plain.parameters);

   // unknown node types are reported, and the other objects still draw
   const auto bad_shape = addShape(scene, library, "sphere", "union");
   const auto bad_modifier = addShape(scene, library, "torus", "union");
   scene.find(bad_shape)->shape.type_id = "no_such_primitive";
   NodeInstance unknown_modifier;
   unknown_modifier.type_id = "no_such_modifier";
   scene.find(bad_modifier)->modifiers.push_back(unknown_modifier);
   const auto with_unknown = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(with_unknown.errors.size() == 2);
   CHECK(with_unknown.code == plain.code);
}

TEST_CASE(shaderGeneratorHandlesEmptyScenesAndGroups)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const auto empty = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(empty.errors.empty());
   CHECK(bracketsBalanced(empty.code));

   scene.insert(scene.makeGroup("empty", *library.find("union")), root_id, 0);
   const auto group = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(group.errors.empty());
   CHECK(bracketsBalanced(group.code));
   const auto shading = embeddedText("shaders/shading.glsl");
   dumpForValidation("empty_baked.frag", empty.code + "\n" + shading);
   dumpForValidation("empty_group_live.frag", group.code + "\n" + shading);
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

TEST_CASE(shaderGeneratorKeepsTheCodeWhenTheLastPartOfAKindGoes)
{
   const auto library = embeddedLibrary();
   Scene scene;
   addShape(scene, library, "box", "union");
   const auto twisted = addShape(scene, library, "capsule", "union");
   scene.find(twisted)->modifiers.push_back(NodeInstance::fromType(*library.find("twist")));
   const auto before = generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing);

   scene.remove(twisted);
   CHECK(generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing).code != before.code);
   const auto kept = generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing, &before.kept);
   CHECK(kept.errors.empty());
   CHECK(kept.code == before.code);
}

TEST_CASE(shaderGeneratorKeepsCodeAcrossSurfaceCoordinates)
{
   // SurfaceInfo carries the surface coordinates only while something reads them, so code kept from a scene without
   // such a reader has to fit a scene with one, and the other way round, or the editor's program does not compile
   const auto library = embeddedLibrary();
   const auto crochet = [&](SceneObject& shape)
   {
      MaterialLayer layer;
      layer.setLook(*library.find("crochet"), library);
      shape.material = {layer};
   };
   Scene plain;
   addShape(plain, library, "sphere", "union");
   Scene knitted = plain;
   crochet(*knitted.find(addShape(knitted, library, "capsule", "union")));

   const auto compiles = [&](const std::string& name, const Scene& scene, const KeptCode& kept)
   {
      const auto code = generateSceneCode(scene, library, ParameterBinding::Live, nullptr, GroupLayout::Editing, &kept);
      CHECK(code.errors.empty());
      dumpForValidation(name, code.code + "\n" + embeddedText("shaders/shading.glsl"));
      return code;
   };
   const auto from_plain = generateSceneCode(plain, library, ParameterBinding::Live, nullptr, GroupLayout::Editing);
   const auto gained = compiles("kept_gains_coordinates.frag", knitted, from_plain.kept);
   // every SurfaceInfo the code makes has the same number of fields as the struct
   CHECK(!contains(gained.code, ", surface_normal);"));

   const auto from_knitted = generateSceneCode(knitted, library, ParameterBinding::Live, nullptr, GroupLayout::Editing);
   const auto lost = compiles("kept_loses_coordinates.frag", plain, from_knitted.kept);
   // the functions the knitted scene had still fit once the knitted part is gone
   CHECK(!contains(lost.code, ", surface_normal);"));
}

TEST_CASE(patternsFollowTheCoilOfAGrowingSpiral)
{
   // the profile below the spiral has a 2D modifier, and both a layer and a displacement read where the coil runs
   const auto library = embeddedLibrary();
   Scene scene;
   auto& shape = *scene.find(addShape(scene, library, "rectangle", "union"));
   auto displacement = NodeInstance::fromType(*library.find("pattern_displacement"));
   displacement.pattern = {NodeInstance::fromType(*library.find("crochet_stitches"))};
   shape.modifiers = {
      NodeInstance::fromType(*library.find("offset_2d")), NodeInstance::fromType(*library.find("growing_spiral")), displacement
   };
   MaterialLayer layer = basicMaterial(library, glm::vec3(0.5f), 0.5f, 0.0f);
   layer.space = MaterialSpace::AlongSurface;
   layer.bump.pattern = NodeInstance::fromType(*library.find("ribs"));
   shape.material = {layer};
   const auto shading = embeddedText("shaders/shading.glsl");
   for (const auto binding : {ParameterBinding::Live, ParameterBinding::Baked})
   {
      const auto coil = generateSceneCode(scene, library, binding);
      CHECK(coil.errors.empty());
      dumpForValidation((binding == ParameterBinding::Live) ? "spiral_live.frag" : "spiral_baked.frag", coil.code + "\n" + shading);
   }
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
   // baked code carries its values inline, as Shadertoy and print exports need
   CHECK(!contains(baked.code, "buffer"));
   CHECK(baked.parameters.empty());

   const auto shading = embeddedText("shaders/shading.glsl");
   dumpForValidation("viewport_live.frag", live.code + "\n" + shading);
   dumpForValidation("viewport_baked.frag", baked.code + "\n" + shading);
}

TEST_CASE(shaderGeneratorReadsTheShapeAgainForReliefOnOneSide)
{
   const auto library = embeddedLibrary();
   const auto relief = [&](const char* pattern)
   {
      const auto& type = *library.find("pattern_displacement");
      auto modifier = NodeInstance::fromType(type);
      modifier.pattern = {NodeInstance::fromType(*library.find(pattern))};
      modifier.values.at(static_cast<std::size_t>(type.parameterIndex("covers"))).x = 1.0f;
      return modifier;
   };
   // two reliefs with a warp and a rounding below them, on a shape, a drawn profile and a group
   const std::vector<NodeInstance> stack = {
      NodeInstance::fromType(*library.find("twist")), relief("ribs"), NodeInstance::fromType(*library.find("shell")), relief("weave")
   };
   Scene scene;
   scene.find(addShape(scene, library, "box", "union"))->modifiers = stack;
   auto& profile = *scene.find(addShape(scene, library, "circle", "union"));
   profile.modifiers = {NodeInstance::fromType(*library.find("extrude"))};
   profile.modifiers.insert(profile.modifiers.end(), stack.begin(), stack.end());
   auto group = scene.makeGroup("Group", *library.find("union"));
   group.modifiers = stack;
   const auto group_id = scene.insert(std::move(group), root_id, 2);
   scene.insert(scene.makeShape(*library.find("sphere"), *library.find("union")), group_id, 0);

   const auto shading = embeddedText("shaders/shading.glsl");
   for (const auto binding : {ParameterBinding::Live, ParameterBinding::Baked})
   {
      const auto code = generateSceneCode(scene, library, binding);
      CHECK(code.errors.empty());
      CHECK(bracketsBalanced(code.code));
      CHECK(!contains(code.code, "@P@"));
      dumpForValidation((binding == ParameterBinding::Live) ? "one_sided_live.frag" : "one_sided_baked.frag", code.code + "\n" + shading);
   }
}

TEST_CASE(shaderGeneratorGivesRowPatternsHowTheShapeIsBuilt)
{
   const auto library = embeddedLibrary();
   const auto crochet = [&](SceneObject& shape)
   {
      MaterialLayer layer;
      layer.setLook(*library.find("crochet"), library);
      shape.material = {layer};
      auto displacement = NodeInstance::fromType(*library.find("pattern_displacement"));
      displacement.pattern = {NodeInstance::fromType(*library.find("crochet_stitches"))};
      shape.modifiers = {displacement};
   };
   Scene scene;
   crochet(*scene.find(addShape(scene, library, "sphere", "union")));
   const auto box = addShape(scene, library, "box", "union");
   crochet(*scene.find(box));
   const auto code = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(code.errors.empty());
   // the sphere's look, each corner of its bump and its displacement read where the rows go; the box does not say
   const auto sphere_coordinates = [](const std::string& text)
   {
      const std::string name = "prim_sphere_coordinates(";
      auto count = 0;
      for (auto at = text.find(name); at != std::string::npos; at = text.find(name, at + 1))
      {
         ++count;
      }
      return count - 1;  // less the definition
   };
   CHECK(sphere_coordinates(code.code) == 3);
   CHECK(contains(code.code, "noSurfaceCoordinates()"));
   dumpForValidation("surface_coordinates_live.frag", code.code + "\n" + embeddedText("shaders/shading.glsl"));

   // a scene where nothing reads them gets the code it had before the coordinates existed: none of it is written
   Scene plain;
   plain.find(addShape(plain, library, "sphere", "union"))->material = {basicMaterial(library, glm::vec3(0.5f), 0.5f, 0.0f)};
   CHECK(!contains(generateSceneCode(plain, library, ParameterBinding::Baked).code, "SurfaceCoordinates"));

   // a posed Skeleton gives its coordinates from the ball list written with each link's place in its part
   Scene toy;
   const int body = addShape(toy, library, "skeleton", "union");
   crochet(*toy.find(body));
   toy.find(body)->shape.balls = {{{0, 0, 0}, 20, -1}, {{-15, 0, 10}, 8, 0}, {{-45, 0, 0}, 7, 1}, {{15, 0, 10}, 8, 0}, {{45, 0, 0}, 7, 3}};
   animation::setKey(toy.animation, body, "pose.2", 1.0f, {0, 0, 30}, Interpolation::Smooth);
   for (const auto binding : {ParameterBinding::Live, ParameterBinding::Baked})
   {
      const auto posed = generateSceneCode(toy, library, binding);
      CHECK(posed.errors.empty());
      CHECK(contains(posed.code, "prim_skeleton_coordinates(q"));
      const auto name = (binding == ParameterBinding::Live) ? "skeleton_coordinates_live.frag" : "skeleton_coordinates_baked.frag";
      dumpForValidation(name, posed.code + "\n" + embeddedText("shaders/shading.glsl"));
   }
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

TEST_CASE(exportedCodeCarriesPicturesOrSaysWhy)
{
   // a decal on top of other layers; one that cannot be read must not cover them
   const auto library = embeddedLibrary();
   Scene scene;
   const int id = scene.insert(scene.makeShape(*library.find("sphere"), *library.find("union")), root_id, 0);
   MaterialLayer decal;
   decal.look = NodeInstance::fromType(*library.find("basic"));
   // a black square on white, 2 x 2 pixels
   const std::string bitmap(
      "BM\x46\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\2\0\0\0\2\0\0\0\1\0\x18\0\0\0\0\0\x10\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0"
      "\0\0\0\xff\xff\xff\0\0\xff\xff\xff\xff\xff\xff\0\0",
      70
   );
   decal.image = {std::make_shared<const std::string>(bitmap), "logo.bmp", 3, 5, 0, 0, 0, 1.0f, false};
   scene.find(id)->material.push_back(decal);
   const auto readable = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(readable.errors.empty() && readable.warnings.empty());
   dumpForValidation("picture_shadertoy.glsl", exportShadertoy(scene, library, {}));

   scene.find(id)->material.back().image.bytes = std::make_shared<const std::string>("no picture");
   CHECK(generateSceneCode(scene, library, ParameterBinding::Baked).errors.size() == 1);
}
