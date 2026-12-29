#include <cmath>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <string>

#include "check.h"
#include "core/geartrain.h"
#include "core/scenejson.h"
#include "core/shadertoyexport.h"
#include "shadertesthelpers.h"

namespace
{
constexpr int root_id = 0;
constexpr float tolerance = 1e-3f;

bool near(double a, double b)
{
   return std::abs(a - b) < tolerance;
}

int addGear(Scene& scene, const NodeLibrary& library, float teeth, float module, int parent = root_id)
{
   const int id = scene.insert(scene.makeShape(*library.find("spur_gear"), *library.find("union")), parent, 100);
   auto& values = scene.find(id)->shape.values;
   values[0].x = teeth;
   values[1].x = module;
   return id;
}

Drive byHand(DriveKind kind, int driver)
{
   Drive drive{kind, driver};
   drive.placed_by_hand = true;
   return drive;
}

/// \brief how many teeth of a gear lie between its first tooth and a world direction.
double teethTowards(const Scene& scene, int id, const glm::vec3& direction)
{
   const auto local = glm::inverse(scene.worldMatrix(id)) * glm::vec4(direction, 0.0f);
   return std::atan2(local.y, local.x) / 6.283185307 * scene.find(id)->shape.values[0].x;
}

/// \brief true when the two gears stand at the right distance and a tooth of one always faces a gap of the other.
bool meshed(const Scene& scene, int driver, int driven)
{
   const auto between = glm::vec3(scene.worldMatrix(driven)[3] - scene.worldMatrix(driver)[3]);
   const auto& a = scene.find(driver)->shape.values;
   const auto& b = scene.find(driven)->shape.values;
   const double sum = teethTowards(scene, driver, between) + teethTowards(scene, driven, -between);
   const double difference = teethTowards(scene, driver, between) - teethTowards(scene, driven, -between);
   // seen from the front the teeth run towards each other; a gear seen from behind counts the other way
   const bool same_side = glm::dot(glm::vec3(scene.worldMatrix(driver)[2]), glm::vec3(scene.worldMatrix(driven)[2])) > 0.0f;
   const double phase = (same_side ? sum : difference) - 0.5;
   return near(glm::length(between), 0.5 * a[1].x * (a[0].x + b[0].x)) && (std::abs(phase - std::round(phase)) < 0.01);
}
}  // namespace

TEST_CASE(aGearTrainStaysInMeshWhateverChanges)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const int first = addGear(scene, library, 20, 2);
   const int second = addGear(scene, library, 33, 1);
   const int pinion = addGear(scene, library, 9, 0.7f);
   const int group = scene.insert(scene.makeGroup("tilted", *library.find("union")), root_id, 100);
   scene.find(group)->transform.rotation_degrees = {20, 40, 60};
   const int last = addGear(scene, library, 41, 1, group);
   scene.find(first)->transform.position = {5, 6, 7};
   scene.find(first)->transform.rotation_degrees = {90, 0, 25};
   scene.find(second)->transform.position = {80, -30, 60};  // 36 mm in front of the first gear's teeth

   CHECK(geartrain::connect(scene, library, second, byHand(DriveKind::Mesh, first)).empty());
   CHECK(geartrain::connect(scene, library, pinion, {DriveKind::Axle, second, 13.0f, 6.0f}).empty());
   CHECK(geartrain::connect(scene, library, last, {DriveKind::Mesh, pinion, 200.0f, 0.0f, true}).empty());
   const auto all_meshed = [&]() { return meshed(scene, first, second) && meshed(scene, pinion, last); };
   CHECK(all_meshed());

   for (const float turn : {1.0f, 77.0f, 1234.5f})
   {
      scene.find(first)->transform.turn_degrees = turn;
      geartrain::settle(scene, library);
      CHECK(all_meshed());
   }
   scene.find(first)->shape.values[0].x = 31;
   scene.find(first)->transform.position = {0, 50, 0};
   scene.find(last)->shape.values[0].x = 12;
   CHECK(geartrain::settle(scene, library));
   CHECK(all_meshed());
   CHECK(!geartrain::settle(scene, library));  // nothing left to correct

   // 31 : 33 turns the second gear backwards, 9 : 12 the last one, which is seen from behind
   const auto law = geartrain::turnLaw(scene, library, last);
   CHECK(law && (law->root_id == first) && near(law->ratio, -(31.0 / 33.0) * (9.0 / 12.0)));
}

TEST_CASE(aDriveThatMakesNoSenseIsRefused)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const int first = addGear(scene, library, 20, 1);
   const int second = addGear(scene, library, 40, 1);
   const int ball = scene.insert(scene.makeShape(*library.find("sphere"), *library.find("union")), root_id, 100);
   CHECK(geartrain::connect(scene, library, second, {DriveKind::Mesh, first}).empty());
   CHECK(!geartrain::connect(scene, library, first, {DriveKind::Mesh, second}).empty());  // a ring
   CHECK(!geartrain::connect(scene, library, ball, {DriveKind::Mesh, first}).empty());    // no teeth
   CHECK(!geartrain::connect(scene, library, first, {DriveKind::Axle, first}).empty());
   CHECK(geartrain::connect(scene, library, ball, {DriveKind::Axle, second}).empty());

   scene.remove(first);
   geartrain::settle(scene, library);
   CHECK(scene.find(second)->drive.kind == DriveKind::None);
   CHECK(scene.find(ball)->drive.driver_id == second);
}

TEST_CASE(aSavedGearTrainRunsInTheAnimation)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const int first = addGear(scene, library, 12, 1);
   const int second = addGear(scene, library, 48, 1);
   geartrain::connect(scene, library, second, {DriveKind::Mesh, first, 30.0f});
   animation::setKey(scene.animation, first, "turn", 0.0f, glm::vec3(0.0f), Interpolation::Linear);
   animation::setKey(scene.animation, first, "turn", 4.0f, glm::vec3(1440.0f, 0.0f, 0.0f), Interpolation::Linear);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   CHECK(loaded.find(second)->drive == scene.find(second)->drive);

   const float before = loaded.find(second)->transform.turn_degrees;
   animation::apply(loaded, library, 4.0f);
   CHECK(near(loaded.find(first)->transform.turn_degrees, 1440.0));
   CHECK(near(loaded.find(second)->transform.turn_degrees - before, -360.0));
   CHECK(meshed(loaded, first, second));
   CHECK(!animation::checkTarget(loaded, library, second, "turn").empty());
   dumpForValidation("gear_train_shadertoy.glsl", exportShadertoy(loaded, library, ShadertoyOptions{}));
}

TEST_CASE(aCopiedGearTrainDrivesItself)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const int first = addGear(scene, library, 12, 1);
   const int second = addGear(scene, library, 24, 1);
   geartrain::connect(scene, library, second, {DriveKind::Mesh, first});
   const int group = scene.groupObjects({first, second}, *library.find("union"));
   SceneObject copy = scene.duplicate(group);
   CHECK(copy.children[1].drive.driver_id == copy.children[0].id);
}
