#include <algorithm>
#include <cmath>
#include <filesystem>
#include <glm/gtc/matrix_transform.hpp>

#include "check.h"
#include "core/outlinecurve.h"
#include "core/outlinetangents.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"

namespace
{
constexpr auto tolerance = 1e-4f;

struct Fixture
{
   NodeLibrary library;
   Scene scene;
   const NodeType* box = nullptr;
   const NodeType* sphere = nullptr;
   const NodeType* add = nullptr;
   const NodeType* subtract = nullptr;

   Fixture()
   {
      library.loadEmbedded();
      box = library.find("box");
      sphere = library.find("sphere");
      add = library.findOperation(BooleanMode::Union, "sharp");
      subtract = library.findOperation(BooleanMode::Subtract, "smooth");
   }

   int addShape(const NodeType& type, int parent_id = 0)
   {
      return scene.insert(scene.makeShape(type, *add), parent_id, static_cast<int>(scene.find(parent_id)->children.size()));
   }
};

bool near(const glm::vec3& a, const glm::vec3& b)
{
   return glm::all(glm::lessThan(glm::abs(a - b), glm::vec3(tolerance)));
}

std::vector<int> childIds(const SceneObject& group)
{
   std::vector<int> ids;
   for (const auto& child : group.children)
   {
      ids.push_back(child.id);
   }
   return ids;
}
}  // namespace

TEST_CASE(imageLayersRoundTripAndUpdateLive)
{
   Fixture f;
   auto id = f.addShape(*f.box);
   auto& layer = f.scene.find(id)->material.emplace_back();
   layer.look = NodeInstance::fromType(*f.library.find("basic"));
   layer.image = {std::make_shared<const std::string>("\0\xff\x01", 3), "logo.png", 2, 35, 90, 3, -2, 0.7f, false};
   auto saved = sceneToJson(f.scene, f.library);
   Scene copy;
   std::string error;
   CHECK(sceneFromJson(saved, f.library, copy, error));
   CHECK(sceneToJson(copy, f.library) == saved);
   const auto before = generateSceneCode(copy, f.library, ParameterBinding::Live);
   CHECK(before.images.size() == 1);
   CHECK(before.errors.empty());
   layer.image.angle = 15;
   const auto after = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(before.code == after.code);
   CHECK(before.parameters != after.parameters);
   CHECK(!generateSceneCode(f.scene, f.library, ParameterBinding::Baked).errors.empty());
}

TEST_CASE(decalsKeepTheirPartAndOnlyTheyAddDecalCode)
{
   Fixture f;
   auto id = f.addShape(*f.library.find("sphere"));
   auto& layer = f.scene.find(id)->material.emplace_back();
   layer.look = NodeInstance::fromType(*f.library.find("basic"));
   layer.image = {std::make_shared<const std::string>("\0\xff\x01", 3), "logo.png", 2, 35, 0, 0, 0, 1.0f, false};
   // a planar image: no decal code, and no part in the file
   CHECK(generateSceneCode(f.scene, f.library, ParameterBinding::Live).code.find("decalImage") == std::string::npos);
   CHECK(sceneToJson(f.scene, f.library)["objects"][0]["material"][0]["image"].count("part") == 0);

   layer.image.projection = image_projection_surface;
   layer.image.part = 0;
   const auto saved = sceneToJson(f.scene, f.library);
   Scene copy;
   std::string error;
   CHECK(sceneFromJson(saved, f.library, copy, error));
   CHECK(copy.find(id)->material[0].image.part == 0);
   const auto decal = generateSceneCode(copy, f.library, ParameterBinding::Live);
   CHECK(decal.errors.empty());
   CHECK(decal.code.find("decalImage(layer_image_0, object_info.coordinates") != std::string::npos);
}

TEST_CASE(bumpRoundTripsUpdatesLiveAndCostsNothingWhenEmpty)
{
   Fixture f;
   auto id = f.addShape(*f.box);
   auto& layer = f.scene.find(id)->material.emplace_back();
   layer.look = NodeInstance::fromType(*f.library.find("basic"));
   const auto plain = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(plain.code.find("#define SCENE_HAS_BUMP") == std::string::npos);
   CHECK(sceneToJson(f.scene, f.library)["objects"][0]["material"][0].count("bump") == 0);

   layer.bump.pattern = NodeInstance::fromType(*f.library.find("noise_relief"));
   layer.bump.strength = 1.5f;
   layer.bump.shade = 0.25f;
   auto saved = sceneToJson(f.scene, f.library);
   Scene copy;
   std::string error;
   CHECK(sceneFromJson(saved, f.library, copy, error));
   CHECK(sceneToJson(copy, f.library) == saved);
   CHECK(checkSceneJson(saved, f.library).empty());

   const auto before = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(before.errors.empty());
   CHECK(before.code.find("#define SCENE_HAS_BUMP") != std::string::npos);
   layer.bump.strength = 0.5f;
   const auto after = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(before.code == after.code);
   CHECK(before.parameters != after.parameters);
}

TEST_CASE(patternDisplacementRoundTripsAndReadsItsPattern)
{
   Fixture f;
   auto id = f.addShape(*f.box);
   auto& modifier = f.scene.find(id)->modifiers.emplace_back(NodeInstance::fromType(*f.library.find("pattern_displacement")));
   // without a pattern the modifier does nothing and costs nothing
   const auto plain = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(plain.errors.empty());
   CHECK(plain.code.find("noise_relief") == std::string::npos);

   modifier.pattern.push_back(NodeInstance::fromType(*f.library.find("noise_relief")));
   auto saved = sceneToJson(f.scene, f.library);
   Scene copy;
   std::string error;
   CHECK(sceneFromJson(saved, f.library, copy, error));
   CHECK(sceneToJson(copy, f.library) == saved);
   CHECK(checkSceneJson(saved, f.library).empty());

   const auto live = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(live.errors.empty());
   CHECK(live.code.find("height = clamp(pat_") != std::string::npos);
   const auto baked = generateSceneCode(f.scene, f.library, ParameterBinding::Baked);
   CHECK(baked.errors.empty());
   CHECK(baked.parameters.empty());
}

TEST_CASE(materialsWithABumpLineFillAndClearTheLayersBump)
{
   Fixture f;
   MaterialLayer layer;
   layer.setLook(*f.library.find("crochet"), f.library);
   CHECK(layer.bump.pattern.type_id == "crochet_stitches");
   layer.setLook(*f.library.find("wood"), f.library);
   CHECK(layer.bump.empty());

   // a bump the user picked stays when the material changes
   layer.bump.pattern = NodeInstance::fromType(*f.library.find("noise_relief"));
   layer.setLook(*f.library.find("basic"), f.library);
   CHECK(layer.bump.pattern.type_id == "noise_relief");
}

TEST_CASE(referenceImagesRoundTripOutsideTheModel)
{
   Fixture f;
   f.addShape(*f.box);
   const auto before = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(!sceneToJson(f.scene, f.library).contains("references"));
   ImageReference ref;
   ref.name = "side.png";
   ref.bytes = std::make_shared<const std::string>("\0\xff\x01\x02", 4);
   ref.plane = ImageReference::Plane::Left;
   ref.center = {25, -42, 12};
   ref.width_mm = 167.5f;
   ref.opacity = 0.35f;
   ref.visible = false;
   f.scene.references.push_back(ref);
   const auto saved = sceneToJson(f.scene, f.library);
   CHECK(saved["references"][0]["image_base64"] == "AP8BAg==");
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(saved, f.library, loaded, error));
   CHECK(sceneToJson(loaded, f.library) == saved);
   CHECK(loaded.references.size() == 1);
   CHECK(*loaded.references[0].bytes == *ref.bytes);
   const auto after = generateSceneCode(loaded, f.library, ParameterBinding::Live);
   CHECK(before.code == after.code);
   CHECK(before.parameters == after.parameters);
   auto broken = saved;
   broken["references"][0]["width_mm"] = 0;
   CHECK(!sceneFromJson(broken, f.library, loaded, error));
   broken = saved;
   broken["references"][0]["image_base64"] = "bad!";
   CHECK(!sceneFromJson(broken, f.library, loaded, error));
   CHECK(sceneToJson(loaded, f.library) == saved);
}

TEST_CASE(insertNamesAndNumbersShapes)
{
   Fixture f;
   const auto first = f.addShape(*f.box);
   const auto second = f.addShape(*f.box);
   const auto ball = f.addShape(*f.sphere);
   CHECK(first == 1);
   CHECK(second == 2);
   CHECK(f.scene.find(first)->name == "Box 1");
   CHECK(f.scene.find(second)->name == "Box 2");
   CHECK(f.scene.find(ball)->name == "Sphere 1");
   CHECK(f.scene.find(first)->shape.values.size() == f.box->parameters.size());
   CHECK(f.scene.root().children.size() == 3);
   CHECK(f.scene.parentOf(first) == &f.scene.root());
   CHECK(f.scene.parentOf(0) == nullptr);
   CHECK(f.scene.find(99) == nullptr);
}

TEST_CASE(insertIntoAShapeIsRefused)
{
   Fixture f;
   const auto shape = f.addShape(*f.box);
   CHECK(f.scene.insert(f.scene.makeShape(*f.box, *f.add), shape, 0) == 0);
}

TEST_CASE(removeTakesTheSubtree)
{
   Fixture f;
   const auto group = f.scene.insert(f.scene.makeGroup("Parts", *f.add), 0, 0);
   const auto inner = f.addShape(*f.box, group);
   CHECK(f.scene.remove(group));
   CHECK(f.scene.find(inner) == nullptr);
   CHECK(!f.scene.remove(group));
   CHECK(!f.scene.remove(0));
}

TEST_CASE(moveReordersAndReparents)
{
   Fixture f;
   const auto a = f.addShape(*f.box);
   const auto b = f.addShape(*f.box);
   const auto c = f.addShape(*f.box);

   // index means "before the object now at this index"
   CHECK(f.scene.move(a, 0, 3));
   CHECK(childIds(f.scene.root()) == (std::vector<int>{b, c, a}));
   CHECK(f.scene.move(a, 0, 0));
   CHECK(childIds(f.scene.root()) == (std::vector<int>{a, b, c}));

   const auto group = f.scene.insert(f.scene.makeGroup("Parts", *f.add), 0, 3);
   CHECK(f.scene.move(b, group, 0));
   CHECK(f.scene.parentOf(b)->id == group);
   CHECK(childIds(f.scene.root()) == (std::vector<int>{a, c, group}));
}

TEST_CASE(groupCannotMoveIntoItself)
{
   Fixture f;
   const auto outer = f.scene.insert(f.scene.makeGroup("Outer", *f.add), 0, 0);
   const auto inner = f.scene.insert(f.scene.makeGroup("Inner", *f.add), outer, 0);
   CHECK(!f.scene.move(outer, outer, 0));
   CHECK(!f.scene.move(outer, inner, 0));
   CHECK(!f.scene.move(0, outer, 0));
   CHECK(f.scene.parentOf(inner)->id == outer);
}

TEST_CASE(groupKeepsThePlaceOfTheFirstObject)
{
   Fixture f;
   const auto a = f.addShape(*f.box);
   const auto b = f.addShape(*f.box);
   const auto c = f.addShape(*f.box);
   const auto d = f.addShape(*f.box);
   const auto group = f.scene.groupObjects({d, b}, *f.subtract);
   CHECK(group != 0);
   CHECK(childIds(f.scene.root()) == (std::vector<int>{a, group, c}));
   const auto* made = f.scene.find(group);
   CHECK(made->kind == SceneObject::Kind::Group);
   CHECK(made->name == "Group 1");
   CHECK(made->operation.type_id == "subtract_smooth");
   CHECK(childIds(*made) == (std::vector<int>{b, d}));

   CHECK(f.scene.groupObjects({a, b}, *f.add) == 0);  // b is no longer a sibling of a
   CHECK(f.scene.groupObjects({}, *f.add) == 0);
}

TEST_CASE(duplicateGetsFreshIds)
{
   Fixture f;
   const auto group = f.scene.insert(f.scene.makeGroup("Parts", *f.add), 0, 0);
   const auto inner = f.addShape(*f.box, group);
   auto copy = f.scene.duplicate(group);
   CHECK(copy.id != group);
   CHECK(copy.children.size() == 1);
   CHECK(copy.children[0].id != inner);
   CHECK(copy.children[0].name == "Box 1");
   const auto copy_id = f.scene.insert(copy, 0, 1);
   CHECK(f.scene.find(copy_id) != nullptr);

   const auto box_copy = f.scene.insert(f.scene.duplicate(inner), group, 1);
   CHECK(f.scene.find(box_copy)->name == "Box 2");
}

TEST_CASE(worldMatrixFollowsTheParents)
{
   Fixture f;
   const auto group = f.scene.insert(f.scene.makeGroup("Parts", *f.add), 0, 0);
   const auto shape = f.addShape(*f.box, group);
   f.scene.find(group)->transform.position = glm::vec3(10.0f, 0.0f, 0.0f);
   f.scene.find(group)->transform.rotation_degrees = glm::vec3(0.0f, 0.0f, 90.0f);
   f.scene.find(shape)->transform.position = glm::vec3(5.0f, 0.0f, 0.0f);
   f.scene.find(shape)->transform.scale = glm::vec3(2.0f);

   const auto world = f.scene.worldMatrix(shape);
   CHECK(near(glm::vec3(world * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), glm::vec3(10.0f, 5.0f, 0.0f)));
   CHECK(near(glm::vec3(world * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)), glm::vec3(10.0f, 7.0f, 0.0f)));
}

TEST_CASE(rotationAppliesXThenYThenZ)
{
   Transform transform;
   transform.rotation_degrees = glm::vec3(90.0f, 90.0f, 0.0f);
   // X turns +Y into +Z, then Y turns +Z into +X
   CHECK(near(glm::vec3(transform.toParent() * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)), glm::vec3(1.0f, 0.0f, 0.0f)));
}

TEST_CASE(jsonRoundTripKeepsEverything)
{
   Fixture f;
   const auto group = f.scene.insert(f.scene.makeGroup("Parts", *f.subtract), 0, 0);
   const auto shape = f.addShape(*f.box, group);
   auto* box = f.scene.find(shape);
   box->shape.values[0] = glm::vec3(7.5f, 0.0f, 0.0f);
   box->transform.position = glm::vec3(4.0f, 5.0f, 6.0f);
   box->material = {basicMaterial(f.library, glm::vec3(0.1f, 0.2f, 0.3f), 0.5f, 0.0f)};
   MaterialLayer rust;
   rust.look = NodeInstance::fromType(*f.library.find("rust"));
   rust.mask = NodeInstance::fromType(*f.library.find("cavities"));
   rust.amount = 0.25f;
   rust.invert_mask = true;
   rust.space = MaterialSpace::World;
   box->material.push_back(rust);
   box->visible = false;
   auto twist = NodeInstance::fromType(*f.library.find("twist"));
   twist.enabled = false;
   box->modifiers.push_back(twist);
   auto unknown = NodeInstance{"from_a_plugin", {glm::vec3(7.0f, 8.0f, 9.0f)}, true};
   box->modifiers.push_back(unknown);

   const auto json = sceneToJson(f.scene, f.library);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   CHECK(error.empty());
   CHECK(loaded.nextId() == f.scene.nextId());
   CHECK(sceneToJson(loaded, f.library) == json);

   const auto* read = loaded.find(shape);
   CHECK(read != nullptr);
   if (read == nullptr)
   {
      return;
   }
   CHECK(loaded.parentOf(shape)->id == group);
   CHECK(loaded.find(group)->operation.type_id == "subtract_smooth");
   CHECK(read->shape.values[0] == glm::vec3(7.5f, 0.0f, 0.0f));
   CHECK(read->transform.position == glm::vec3(4.0f, 5.0f, 6.0f));
   CHECK(!read->visible);
   CHECK(read->material.size() == 2);
   CHECK((read->material.size() == 2) && (read->material[0].look.values[0] == glm::vec3(0.1f, 0.2f, 0.3f)));
   CHECK((read->material.size() == 2) && (read->material[1].mask.type_id == "cavities") && read->material[1].invert_mask);
   CHECK((read->material.size() == 2) && (read->material[1].space == MaterialSpace::World));
   CHECK(read->modifiers.size() == 2);
   CHECK(!read->modifiers[0].enabled);
   CHECK(read->modifiers[1].type_id == "from_a_plugin");
   CHECK(read->modifiers[1].values == unknown.values);
}

TEST_CASE(outlinePointsAreSavedAndEditedWithoutRecompiling)
{
   Fixture f;
   const auto* outline = f.library.find("outline");
   CHECK(outline != nullptr);
   if (outline == nullptr)
   {
      return;
   }
   auto* shape = f.scene.find(f.addShape(*outline));
   shape->modifiers.push_back(NodeInstance::fromType(*f.library.find("extrude")));
   shape->shape.points = {{0.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 2.0f}, {30.0f, 20.0f, outlinecurve::smooth}, {0.0f, 20.0f, 4.5f}};

   auto json = sceneToJson(f.scene, f.library);
   CHECK(checkSceneJson(json, f.library).empty());
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   CHECK(loaded.find(shape->id)->shape.points == shape->shape.points);

   // [x, y] is a sharp corner; any negative rounding is smooth and reads back as -1
   auto& objects = json["objects"];
   const auto object = std::find_if(objects.begin(), objects.end(), [&](const auto& entry) { return entry["id"] == shape->id; });
   CHECK(object != objects.end());
   auto& written = (*object)["shape"]["values"]["points"];
   written[0] = {0.0f, 0.0f};
   written[2] = {30.0f, 20.0f, -5.0f};
   CHECK(sceneFromJson(json, f.library, loaded, error));
   CHECK(loaded.find(shape->id)->shape.points == shape->shape.points);

   shape->shape.points.insert(shape->shape.points.begin() + 1, {{10, -10, outlinecurve::handle}, {20, -10, outlinecurve::handle}});
   const auto flat = outlinecurve::flatten(shape->shape.points);
   CHECK(flat.size() == 3 + outlinecurve::bezier_steps);
   CHECK(flat[outlinecurve::bezier_steps / 2] == glm::vec3(15, -7.5f, 0));
   CHECK(sceneFromJson(sceneToJson(f.scene, f.library), f.library, loaded, error));
   CHECK(loaded.find(shape->id)->shape.points == shape->shape.points);
   shape->shape.points.erase(shape->shape.points.begin() + 1, shape->shape.points.begin() + 3);

   // moving, adding and removing points changes values only, so the viewport keeps its compiled shader
   const auto before = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   shape->shape.points[1].x = 40.0f;
   shape->shape.points.insert(shape->shape.points.begin() + 2, glm::vec3(35.0f, 10.0f, 1.0f));
   const auto after = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   CHECK(after.code == before.code);
   CHECK(after.parameters != before.parameters);

   // the same holds for a curved outline, even once its points flatten to more than the plain room
   shape->shape.points.insert(shape->shape.points.begin() + 1, {{10, -10, outlinecurve::handle}, {20, -10, outlinecurve::handle}});
   const auto curved = generateSceneCode(f.scene, f.library, ParameterBinding::Live);
   for (int i = 0; i < 4; ++i)
   {
      shape->shape.points.push_back({50.0f + i, 30.0f, outlinecurve::handle});
      shape->shape.points.push_back({50.0f + i, 35.0f, outlinecurve::handle});
      shape->shape.points.push_back({45.0f + i, 40.0f, 0.0f});
   }
   CHECK(outlinecurve::flatten(shape->shape.points).size() > 32);
   CHECK(generateSceneCode(f.scene, f.library, ParameterBinding::Live).code == curved.code);
}

TEST_CASE(outlineInsertSplitsBezierEdgesWithoutChangingTheCurve)
{
   // a corner, a cubic edge to the next corner, and two straight edges back
   const std::vector<glm::vec3> base = {
      {0.0f, 0.0f, 0.0f},
      {10.0f, -20.0f, outlinecurve::handle},
      {20.0f, -20.0f, outlinecurve::handle},
      {30.0f, 0.0f, 0.0f},
      {30.0f, 30.0f, 0.0f},
      {0.0f, 30.0f, 0.0f}
   };
   const auto before = outlinecurve::pieces(base);
   const auto sameCurve = [&](const std::vector<glm::vec3>& other)
   {
      const auto pieces = outlinecurve::pieces(other);
      for (int x = 0; x <= 30; x += 2)
      {
         for (int y = -10; y <= 30; y += 2)
         {
            const glm::vec2 p(static_cast<float>(x), static_cast<float>(y));
            if (std::abs(outlinecurve::signedDistance(before, p) - outlinecurve::signedDistance(pieces, p)) > 0.2f)
            {
               return false;
            }
         }
      }
      return true;
   };

   // clicking the cubic edge near its middle splits it at the nearest curve point and keeps the shape
   auto points = base;
   const int index = outlinecurve::insertOnEdge(points, 0, {15.0f, -15.0f});
   CHECK(index == 3);
   if (index >= 0)
   {
      CHECK(points[static_cast<std::size_t>(index)].z != outlinecurve::handle);
      CHECK(glm::length(glm::vec2(points[static_cast<std::size_t>(index)]) - glm::vec2(15.0f, -15.0f)) < 2.0f);
   }
   CHECK(points.size() == base.size() + 3);
   CHECK(sameCurve(points));

   // the halfway insert on a curved edge also keeps the shape, at the middle of the curve
   auto halfway = base;
   const int middle = outlinecurve::insertHalfway(halfway, 0);
   CHECK(middle == 3);
   if (middle >= 0)
   {
      CHECK(std::abs(glm::vec2(halfway[static_cast<std::size_t>(middle)]).x - 15.0f) < 0.01f);
      CHECK(std::abs(glm::vec2(halfway[static_cast<std::size_t>(middle)]).y - (-15.0f)) < 0.01f);
   }
   CHECK(sameCurve(halfway));

   // a quadratic edge splits into two quadratic edges
   const std::vector<glm::vec3> quadratic = {
      {0.0f, 0.0f, 0.0f}, {15.0f, 15.0f, outlinecurve::handle}, {30.0f, 0.0f, 0.0f}, {15.0f, -10.0f, 0.0f}
   };
   const auto before_quad = outlinecurve::pieces(quadratic);
   auto split = quadratic;
   const int quad_index = outlinecurve::insertOnEdge(split, 0, {15.0f, 7.5f});
   CHECK(quad_index == 2);
   CHECK(split.size() == quadratic.size() + 2);
   if (quad_index >= 0)
   {
      const auto pieces = outlinecurve::pieces(split);
      CHECK(std::abs(outlinecurve::signedDistance(pieces, {15.0f, 7.5f})) < 0.05f);
      CHECK(std::abs(outlinecurve::signedDistance(before_quad, {15.0f, 7.5f})) < 0.05f);
      CHECK(std::abs(outlinecurve::signedDistance(pieces, {5.0f, 5.0f}) - outlinecurve::signedDistance(before_quad, {5.0f, 5.0f})) < 0.2f);
   }

   // a straight edge still takes the point where it was clicked
   auto straight = base;
   const int straight_index = outlinecurve::insertOnEdge(straight, 3, {30.0f, 12.0f});
   CHECK(straight_index == 4);
   CHECK(straight[4] == glm::vec3(30.0f, 12.0f, outlinecurve::smooth));
}

TEST_CASE(smoothOutlinePointsLieOnTheOutline)
{
   // a rounded corner pulls the outline inside its point; a smooth point keeps it there
   const std::vector<glm::vec3> points = {
      {0.0f, 0.0f, 0.0f},
      {40.0f, 0.0f, 999.0f},
      {44.0f, 20.0f, outlinecurve::smooth},
      {20.0f, 30.0f, outlinecurve::smooth},
      {0.0f, 20.0f, 3.0f}
   };
   const auto pieces = outlinecurve::pieces(points);
   CHECK(std::abs(outlinecurve::signedDistance(pieces, {44.0f, 20.0f})) < 1e-4f);
   CHECK(std::abs(outlinecurve::signedDistance(pieces, {20.0f, 30.0f})) < 1e-4f);
   CHECK(outlinecurve::signedDistance(pieces, {40.0f, 0.0f}) > 1.0f);
   CHECK(outlinecurve::signedDistance(pieces, {20.0f, 15.0f}) < -10.0f);
   CHECK(outlinecurve::signedDistance(pieces, {0.0f, 0.0f}) == 0.0f);
}

TEST_CASE(jsonFillsMissingParametersWithDefaults)
{
   Fixture f;
   const nlohmann::json json = {
      {"format", "isoform-scene"},
      {"version", 1},
      {"objects", {{{"id", 4}, {"name", "Old box"}, {"kind", "shape"}, {"shape", {{"type", "box"}, {"values", {{"height", 2.5}}}}}}}},
   };
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   const auto* box = loaded.find(4);
   CHECK((box != nullptr) && (box->shape.values.size() == 3));
   CHECK((box != nullptr) && (box->shape.values[0] == f.box->parameters[0].default_value));
   CHECK((box != nullptr) && (box->shape.values[2].x == 2.5f));
   CHECK(loaded.nextId() == 5);
}

TEST_CASE(materialLayersFromBeforeTheSpaceSettingKeepFollowingModifiers)
{
   Fixture f;
   const nlohmann::json layer = {{"look", {{"type", "wood"}}}};
   const nlohmann::json json = {
      {"format", "isoform-scene"},
      {"version", 1},
      {"objects", {{{"id", 4}, {"kind", "shape"}, {"shape", {{"type", "box"}}}, {"material", {layer}}}}},
   };
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   const auto* box = loaded.find(4);
   CHECK((box != nullptr) && (box->material.size() == 1) && (box->material[0].space == MaterialSpace::FollowModifiers));
   // a layer made now lays its pattern on the shape as placed, so modifiers do not stretch it
   CHECK(MaterialLayer{}.space == MaterialSpace::Object);
}

TEST_CASE(jsonKeepsTheColourOfScenesFromBeforeMaterialLayers)
{
   Fixture f;
   const nlohmann::json json = {
      {"format", "isoform-scene"},
      {"version", 1},
      {"objects",
       {{{"id", 4},
         {"kind", "shape"},
         {"shape", {{"type", "box"}}},
         {"material", {{"color", {0.2, 0.4, 0.6}}, {"roughness", 0.3}, {"metallic", 1.0}}}}}},
   };
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   const auto* box = loaded.find(4);
   CHECK((box != nullptr) && (box->material.size() == 1));
   if ((box == nullptr) || box->material.empty())
   {
      return;
   }
   const auto& look = box->material[0].look;
   const auto* basic = f.library.find("basic");
   CHECK(look.type_id == "basic");
   CHECK(look.values[static_cast<std::size_t>(basic->parameterIndex("color"))] == glm::vec3(0.2f, 0.4f, 0.6f));
   CHECK(look.values[static_cast<std::size_t>(basic->parameterIndex("metallic"))].x == 1.0f);
}

TEST_CASE(jsonRejectsOtherFiles)
{
   Fixture f;
   Scene loaded;
   std::string error;
   CHECK(!sceneFromJson(nlohmann::json{{"hello", 1}}, f.library, loaded, error));
   CHECK(!error.empty());
   CHECK(!sceneFromJson(nlohmann::json{{"format", "isoform-scene"}, {"version", 99}}, f.library, loaded, error));
   const nlohmann::json duplicate_ids = {
      {"format", "isoform-scene"},
      {"version", 1},
      {"objects", {{{"id", 3}, {"kind", "shape"}}, {{"id", 3}, {"kind", "shape"}}}},
   };
   CHECK(!sceneFromJson(duplicate_ids, f.library, loaded, error));
}

TEST_CASE(sceneFileSavesAndLoads)
{
   Fixture f;
   f.addShape(*f.sphere);
   const auto path = std::filesystem::temp_directory_path() / "scene_test.isoform";
   std::string error;
   CHECK(saveScene(path, f.scene, f.library, error));
   Scene loaded;
   CHECK(loadScene(path, f.library, loaded, error));
   CHECK((loaded.find(1) != nullptr) && (loaded.find(1)->name == "Sphere 1"));
   std::filesystem::remove(path);
}

TEST_CASE(lightsArePlacedSavedAndLoaded)
{
   Fixture f;
   Scene& scene = f.scene;
   const auto sun = scene.insert(scene.makeLight(LightType::Directional), 0, 0);
   const auto omni = scene.insert(scene.makeLight(LightType::Point), 0, 1);
   const auto group = scene.insert(scene.makeGroup("Stage", *f.add), 0, 2);
   const auto spot = scene.insert(scene.makeLight(LightType::Spot), group, 0);
   CHECK(scene.find(sun)->name == "Sun 1");
   CHECK(scene.find(omni)->name == "Omni 1");
   CHECK(scene.find(spot)->name == "Spot 1");
   CHECK(scene.find(spot)->kind == SceneObject::Kind::Light);

   auto* light = scene.find(spot);
   light->light.color = glm::vec3(0.9f, 0.4f, 0.1f);
   light->light.intensity = 3.5f;
   light->light.range = 1234.0f;
   light->light.hotspot_degrees = 20.0f;
   light->light.falloff_degrees = 35.0f;
   light->light.softness = 40.0f;
   light->light.cast_shadows = false;
   light->transform.position = glm::vec3(10.0f, 20.0f, 30.0f);
   light->transform.rotation_degrees = glm::vec3(-45.0f, 0.0f, 0.0f);

   const auto json = sceneToJson(scene, f.library);
   CHECK(checkSceneJson(json, f.library).empty());
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, f.library, loaded, error));
   CHECK(error.empty());
   CHECK(sceneToJson(loaded, f.library) == json);
   // the round trip above proves nothing if the light was never written, so look at a few of its settings
   const auto* read = loaded.find(spot);
   CHECK((read != nullptr) && (read->light.type == LightType::Spot) && (read->light.range == light->light.range));
   CHECK((read != nullptr) && !read->light.cast_shadows);
}

TEST_CASE(sceneCheckFindsABrokenLight)
{
   Fixture f;
   auto scene = nlohmann::json::parse(R"({"format": "isoform-scene", "version": 1, "objects": [
      {"id": 1, "kind": "light", "operation": {"type": "union"}, "light": {"type": "laser"}}]})");
   CHECK(checkSceneJson(scene, f.library).size() == 1u);
   auto missing = nlohmann::json::parse(R"({"format": "isoform-scene", "version": 1, "objects": [
      {"id": 1, "kind": "light", "operation": {"type": "union"}}]})");
   CHECK(checkSceneJson(missing, f.library).size() == 1u);
}

TEST_CASE(lightsReachTheShaderWithAShadowLimit)
{
   Fixture f;
   Scene& scene = f.scene;
   f.addShape(*f.box);
   scene.insert(scene.makeLight(LightType::Directional), 0, 1);
   // lights cast shadows by default
   std::vector<int> casters;
   for (int i = 0; i < 2; ++i)
   {
      casters.push_back(scene.insert(scene.makeLight(LightType::Point), 0, 2 + i));
   }
   const auto generated = generateSceneCode(scene, f.library, ParameterBinding::Baked);
   CHECK(generated.errors.empty());

   // only the first two shadow-casting lights cast shadows, for speed: the third one's setting makes no difference
   scene.find(casters[1])->light.cast_shadows = false;
   CHECK(generateSceneCode(scene, f.library, ParameterBinding::Baked).code == generated.code);
   scene.find(casters[0])->light.cast_shadows = false;
   CHECK(generateSceneCode(scene, f.library, ParameterBinding::Baked).code != generated.code);
   scene.find(casters[0])->light.cast_shadows = true;
   scene.find(casters[1])->light.cast_shadows = true;

   // a light inside a hidden group does not shine
   const auto group = scene.insert(scene.makeGroup("Off", *f.add), 0, 4);
   scene.insert(scene.makeLight(LightType::Spot), group, 0);
   scene.find(group)->visible = false;
   CHECK(generateSceneCode(scene, f.library, ParameterBinding::Baked).code == generated.code);
}

TEST_CASE(lightsBeyondTheLimitAreAWarningNotAnError)
{
   Fixture f;
   for (int i = 0; i <= Light::max_in_scene; ++i)
   {
      f.scene.insert(f.scene.makeLight(LightType::Point), 0, i + 1);
   }
   const auto generated = generateSceneCode(f.scene, f.library, ParameterBinding::Baked);
   // lights left out are a note for the user, not a reason to stop a print export
   CHECK(generated.errors.empty());
   CHECK(generated.warnings.size() == 1);
}

TEST_CASE(liveLightEditsKeepTheShaderCode)
{
   Fixture f;
   Scene& scene = f.scene;
   f.addShape(*f.box);
   const auto lamp = scene.insert(scene.makeLight(LightType::Point), 0, 1);
   scene.insert(scene.makeLight(LightType::Directional), 0, 2);
   const auto before = generateSceneCode(scene, f.library, ParameterBinding::Live);
   CHECK(before.errors.empty());

   // moving, recolouring or brightening a light only changes parameter values, not the code
   scene.find(lamp)->transform.position = glm::vec3(40.0f, 12.0f, 30.0f);
   scene.find(lamp)->light.color = glm::vec3(1.0f, 0.2f, 0.1f);
   scene.find(lamp)->light.intensity = 2.5f;
   const auto after = generateSceneCode(scene, f.library, ParameterBinding::Live);
   CHECK(after.code == before.code);
   CHECK(after.parameters != before.parameters);

   // the light count is still part of the code
   scene.insert(scene.makeLight(LightType::Spot), 0, 3);
   CHECK(generateSceneCode(scene, f.library, ParameterBinding::Live).code != before.code);
}

TEST_CASE(sceneCheckNamesHandWrittenMistakes)
{
   Fixture fixture;
   fixture.addShape(*fixture.box);
   CHECK(checkSceneJson(sceneToJson(fixture.scene, fixture.library), fixture.library).empty());

   // a typo in a parameter, a material where the shape belongs and a repeated id would all load silently
   const auto scene = nlohmann::json::parse(R"({"format": "isoform-scene", "version": 1, "objects": [
      {"id": 1, "operation": {"type": "union"}, "shape": {"type": "sphere", "values": {"radus": 5}}},
      {"id": 1, "operation": {"type": "union"}, "shape": {"type": "metal"}}]})");
   const auto messages = checkSceneJson(scene, fixture.library);
   CHECK(messages.size() == 3u);
}

TEST_CASE(outlineTangentHandlesStayInLineThroughASmoothPoint)
{
   std::vector<glm::vec3> points = {{0.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}, {30.0f, 30.0f, 0.0f}, {0.0f, 30.0f, 0.0f}};
   const auto inLine = [&](int index)
   {
      const glm::vec2 here(points[static_cast<std::size_t>(index)]);
      const glm::vec2 in = glm::vec2(points[static_cast<std::size_t>(outlinetangents::ownHandle(points, index, -1))]) - here;
      const glm::vec2 out = glm::vec2(points[static_cast<std::size_t>(outlinetangents::ownHandle(points, index, 1))]) - here;
      return (std::abs(in.x * out.y - in.y * out.x) < 1e-3f) && (glm::dot(in, out) < 0.0f);
   };

   // the corner gets two handles in line, along the diagonal the outline turns through, and the curve still meets it
   const int index = outlinetangents::addTangents(points, 1);
   CHECK(index >= 0);
   CHECK(points.size() == 8);
   CHECK(inLine(index));
   const auto flat = outlinecurve::flatten(points);
   CHECK(std::ranges::find(flat, glm::vec3(30.0f, 0.0f, 0.0f)) != flat.end());

   // dragging one handle turns the other with it and keeps its length; the point carries both along
   const int outgoing = outlinetangents::ownHandle(points, index, 1);
   const int incoming = outlinetangents::ownHandle(points, index, -1);
   const float length = glm::length(glm::vec2(points[static_cast<std::size_t>(incoming)]) - glm::vec2(30.0f, 0.0f));
   outlinetangents::movePoint(points, outgoing, {45.0f, 5.0f});
   outlinetangents::followHandle(points, outgoing);
   CHECK(inLine(index));
   CHECK(std::abs(glm::length(glm::vec2(points[static_cast<std::size_t>(incoming)]) - glm::vec2(30.0f, 0.0f)) - length) < 1e-3f);
   outlinetangents::movePoint(points, index, {32.0f, 0.0f});
   CHECK(glm::vec2(points[static_cast<std::size_t>(outgoing)]) == glm::vec2(47.0f, 5.0f));

   // removing the handles gives back the plain corner
   const int corner = outlinetangents::removeTangents(points, index);
   CHECK(points.size() == 4);
   CHECK(points[static_cast<std::size_t>(corner)] == glm::vec3(32.0f, 0.0f, 0.0f));
}
