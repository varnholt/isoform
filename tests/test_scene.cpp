#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>

#include "check.h"
#include "core/outlinecurve.h"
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

TEST_CASE(imageAssetPathsAreRelativeToTheSceneFile)
{
   Fixture f;
   const auto directory = std::filesystem::temp_directory_path() / "isoform_image_asset_paths";
   const auto assets = directory / "textures";
   std::filesystem::create_directories(assets);
   const auto asset = assets / "reference.png";
   std::ofstream(asset, std::ios::binary) << "not decoded by scene serialization";

   const int id = f.addShape(*f.box);
   MaterialLayer layer;
   layer.look = NodeInstance::fromType(*f.library.find("image"));
   layer.image_path = asset;
   f.scene.find(id)->material = {layer};
   const auto scene_path = directory / "model.isoform";
   std::string error;
   CHECK(saveScene(scene_path, f.scene, f.library, error));

   const auto json = nlohmann::json::parse(std::ifstream(scene_path));
   CHECK(json["objects"][0]["material"][0]["image"] == "textures/reference.png");

   Scene loaded;
   CHECK(loadScene(scene_path, f.library, loaded, error));
   CHECK(loaded.asset_directory == std::filesystem::absolute(directory));
   CHECK(loaded.find(id)->material[0].image_path == std::filesystem::path("textures/reference.png"));
   const auto generated = generateSceneCode(loaded, f.library, ParameterBinding::Live);
   CHECK(generated.image_paths.size() == 1);
   CHECK(generated.image_paths[0] == std::filesystem::absolute(asset));

   std::filesystem::remove_all(directory);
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
