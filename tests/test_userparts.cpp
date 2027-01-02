#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/partsearch.h"
#include "core/scenejson.h"
#include "core/sculptpaint.h"
#include "core/userparts.h"
#include "sculpttesthelpers.h"

namespace
{
struct Fixture
{
   Fixture()
   {
      library.loadEmbedded();
      std::filesystem::remove_all(folder);
   }

   ~Fixture()
   {
      std::filesystem::remove_all(folder);
   }

   SceneObject shape(const char* type)
   {
      return scene.makeShape(*library.find(type), *library.find("union"));
   }

   NodeLibrary library;
   Scene scene;
   std::filesystem::path folder = std::filesystem::temp_directory_path() / "isoform_test_parts";
};

std::string textOf(const SceneObject& object, const NodeLibrary& library)
{
   Scene scene;
   scene.insert(object, scene.root().id, 0);
   return sceneToJson(scene, library).at("objects").dump();
}
}  // namespace

TEST_CASE(aSavedPartComesBackWholeAndIsPlacedAsACopy)
{
   Fixture f;
   auto group = f.scene.makeGroup("Lamp", *f.library.find("union"));
   group.transform.position = {100.0f, 20.0f, 0.0f};
   auto box = f.shape("box");
   box.modifiers.push_back(NodeInstance::fromType(*f.library.find("twist")));
   MaterialLayer paint;
   paint.setLook(*f.library.find("basic"), f.library);
   box.material.push_back(paint);
   auto ball = f.shape("sphere");
   ball.transform.position = {0.0f, 0.0f, 30.0f};
   ball.operation = NodeInstance::fromType(*f.library.find("subtract"));
   group.children = {box, ball};
   const int id = f.scene.insert(std::move(group), f.scene.root().id, 0);

   UserParts parts;
   CHECK(parts.load(f.folder, f.library).empty());  // no folder yet
   const auto object = userparts::fromScene(f.scene, {id}, {100.0f, 20.0f, 5.0f}, f.library);
   CHECK(object.has_value());
   const auto saved = parts.add(" Desk lamp ", *object, f.library);
   CHECK(saved.has_value());

   UserParts after_restart;
   CHECK(after_restart.load(f.folder, f.library).empty());
   const auto* part = after_restart.find(*saved);
   CHECK((part != nullptr) && (part->card.name == "Desk lamp"));
   CHECK(part->object.transform.position == glm::vec3(0.0f, 0.0f, -5.0f));
   CHECK(part->object.children.size() == 2);
   CHECK(textOf(part->object.children[0], f.library) == textOf(f.scene.find(id)->children[0], f.library));
   CHECK(textOf(part->object.children[1], f.library) == textOf(f.scene.find(id)->children[1], f.library));

   // two copies in a scene that uses the same numbers already; each stands by itself
   const int first = userparts::place(f.scene, *part, {1.0f, 2.0f, 3.0f});
   const int second = userparts::place(f.scene, *part, {0.0f, 0.0f, 0.0f});
   CHECK(f.scene.find(first)->transform.position == glm::vec3(1.0f, 2.0f, -2.0f));
   CHECK(f.scene.find(second)->name == "Desk lamp 2");
   CHECK(f.scene.find(first)->children[0].id != f.scene.find(second)->children[0].id);
   const auto before = textOf(*f.scene.find(first), f.library);
   CHECK(after_restart.replace(*saved, f.shape("cone"), f.library).empty());
   CHECK(textOf(*f.scene.find(first), f.library) == before);

   // a computer without the part opens the scene
   Scene elsewhere;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(f.scene, f.library), f.library, elsewhere, error));
   CHECK(textOf(*elsewhere.find(first), f.library) == before);
}

TEST_CASE(aPartKeepsSculptAndPaint)
{
   Fixture f;
   auto clay = f.shape("sphere");
   clay.kind = SceneObject::Kind::Volume;
   clay.volume = sampledBall(5.0f, 32, 0.5f);
   clay.sculpt_paint = sculptpaint::filled({}, *clay.volume, {1.0f, 0.0f, 0.0f}, {});
   CHECK(sculptpaint::cover(clay.sculpt_paint.at({16, 16, 16})) > 0.9f);
   const int id = f.scene.insert(clay, f.scene.root().id, 0);
   UserParts parts;
   parts.load(f.folder, f.library);
   const auto saved = parts.add("Clay", *userparts::fromScene(f.scene, {id}, glm::vec3(0.0f), f.library), f.library);
   CHECK(saved.has_value());
   const auto& object = parts.find(*saved)->object;
   CHECK((object.volume != nullptr) && (object.volume->size == clay.volume->size));
   CHECK(object.sculpt_paint.at({16, 16, 16}) == clay.sculpt_paint.at({16, 16, 16}));
}

TEST_CASE(gearsInAPartAreDrivenFromInsideOnly)
{
   Fixture f;
   auto group = f.scene.makeGroup("Train", *f.library.find("union"));
   auto motor = f.shape("spur_gear");
   auto inner = f.shape("spur_gear");
   auto outer = f.shape("spur_gear");
   inner.drive = {.kind = DriveKind::Mesh, .driver_id = motor.id};
   outer.drive = {.kind = DriveKind::Mesh, .driver_id = inner.id};
   const int motor_id = motor.id;
   const int outer_id = outer.id;
   group.children = {motor, inner};
   const int train = f.scene.insert(group, f.scene.root().id, 0);
   f.scene.insert(outer, f.scene.root().id, 1);
   UserParts parts;
   parts.load(f.folder, f.library);

   const auto whole = parts.add("Train", *userparts::fromScene(f.scene, {train}, glm::vec3(0.0f), f.library), f.library);
   const auto& copy = *f.scene.find(userparts::place(f.scene, *parts.find(*whole), glm::vec3(0.0f)));
   CHECK(copy.children[1].drive.driver_id == copy.children[0].id);
   CHECK(copy.children[0].id != motor_id);

   const auto alone = userparts::fromScene(f.scene, {outer_id}, glm::vec3(0.0f), f.library);
   CHECK(alone.has_value() && !hasDriver(alone->drive));
}

TEST_CASE(partNamesAreUniqueAndCanChange)
{
   Fixture f;
   UserParts parts;
   parts.load(f.folder, f.library);
   const auto lamp = parts.add("Lamp", f.shape("box"), f.library);
   CHECK(lamp.has_value());
   CHECK(!parts.add("lamp", f.shape("box"), f.library).has_value());
   CHECK(!parts.add("  ", f.shape("box"), f.library).has_value());
   CHECK(parts.freeName("Lamp") == "Lamp 2");
   CHECK(parts.add("L/a:m*p", f.shape("box"), f.library).has_value());  // characters no file name may have
   CHECK(parts.add("con", f.shape("box"), f.library).has_value());      // nor a file called like a device
   CHECK(parts.all().size() == 3);

   CHECK(!parts.rename(*lamp, "CON", f.library).empty());
   CHECK(parts.rename(*lamp, "Torch", f.library).empty());
   CHECK(parts.find(*lamp)->card.name == "Torch");  // the id stays, so favourites keep it
   const auto found = partsearch::find(f.library, "torch", {}, parts.cards());
   CHECK((found.size() == 1) && (found.front().part->id == *lamp));
   CHECK(partsearch::find(f.library, "", UserParts::group, parts.cards()).size() == 3);

   CHECK(parts.remove(*lamp).empty());
   UserParts after_restart;
   after_restart.load(f.folder, f.library);
   CHECK(after_restart.all().size() == 2);
}

TEST_CASE(brokenPartFilesAreNamedAndLeftOut)
{
   Fixture f;
   UserParts parts;
   parts.load(f.folder, f.library);
   CHECK(parts.add("Good", f.shape("box"), f.library).has_value());
   std::ofstream(f.folder / "garbage.isoform") << "{ not json";
   std::ofstream(f.folder / "strange.isoform") << R"({"format":"isoform-scene","version":1,"objects":[{"id":"x","name":7}]})";
   std::string error;
   CHECK(saveScene(f.folder / "empty.isoform", Scene(), f.library, error));
   std::ofstream(f.folder / "notes.txt") << "not a part";
   const auto messages = parts.load(f.folder, f.library);
   CHECK(messages.size() == 3);
   CHECK(std::ranges::any_of(messages, [](const std::string& text) { return text.find("garbage.isoform") != std::string::npos; }));
   CHECK((parts.all().size() == 1) && (parts.all().front().card.name == "Good"));
}

TEST_CASE(severalObjectsBecomeOneGroupOnItsUnderside)
{
   Fixture f;
   auto left = f.shape("box");
   left.transform.position = {-50.0f, 0.0f, 10.0f};
   auto right = f.shape("box");
   right.transform.position = {50.0f, 0.0f, 10.0f};
   auto lamp = f.scene.makeLight(LightType::Point);
   const std::vector<int> ids{right.id, left.id};
   const int light = lamp.id;
   f.scene.insert(left, f.scene.root().id, 0);
   f.scene.insert(right, f.scene.root().id, 1);
   f.scene.insert(lamp, f.scene.root().id, 2);
   const auto box_of = [&](int id) -> std::optional<Bounds>
   {
      const auto at = f.scene.find(id)->transform.position;
      return Bounds{at - 10.1f, at + 10.1f};
   };
   const auto pivot = userparts::pivotOf(f.scene, ids, box_of);
   CHECK(pivot == glm::vec3(0.0f));
   const auto part = userparts::fromScene(f.scene, ids, pivot, f.library);
   CHECK(part.has_value() && (part->children.size() == 2));
   CHECK(part->children[0].id == left.id);  // in the order of the scene, not of the clicks
   CHECK(!userparts::fromScene(f.scene, {light}, pivot, f.library).has_value());
   CHECK(!userparts::fromScene(f.scene, {}, pivot, f.library).has_value());
}
