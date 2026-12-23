#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glm/geometric.hpp>

#include "check.h"
#include "core/animation.h"
#include "core/scenejson.h"
#include "core/shadertoyexport.h"
#include "core/skeleton.h"

namespace
{
constexpr auto root_id = 0;
constexpr auto tolerance = 1e-3f;
constexpr auto dump_folder_variable = "SHADER_DUMP_DIR";  // tools/check_glsl.py sets it to compile the generated code

bool near(const glm::vec3& a, const glm::vec3& b)
{
   return glm::length(a - b) < tolerance;
}

NodeLibrary embeddedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}

/// \brief a sphere that rises and a skeleton arm whose elbow swings, both keyed over two seconds.
Scene animatedScene(const NodeLibrary& library)
{
   Scene scene;
   const int ball = scene.insert(scene.makeShape(*library.find("sphere"), *library.find("union")), root_id, 0);
   const int arm = scene.insert(scene.makeShape(*library.find("skeleton"), *library.find("union")), root_id, 1);
   scene.find(arm)->shape.balls = {{{0, 0, 0}, 8, -1}, {{0, 0, 20}, 6, 0}, {{0, 0, 40}, 4, 1}};
   Animation& animation = scene.animation;
   animation.duration = 2.0f;
   animation::setKey(animation, ball, "position", 0.0f, {0, 0, 0}, Interpolation::Linear);
   animation::setKey(animation, ball, "position", 2.0f, {0, 0, 40}, Interpolation::Linear);
   animation::setKey(animation, ball, "shape.radius", 1.0f, glm::vec3(12.0f), Interpolation::Smooth);
   animation::setKey(animation, arm, "pose.1", 0.0f, {0, 0, 0}, Interpolation::Smooth);
   animation::setKey(animation, arm, "pose.1", 2.0f, {0, 90, 0}, Interpolation::Smooth);
   return scene;
}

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

TEST_CASE(animationPlaysTheSameTimingInTheEditorAndTheExport)
{
   // the editor and the Shadertoy export both wrap the time into the length and ease between keys the same way
   AnimationTrack track{1, "position", Interpolation::Linear, {{0.0f, {0, 0, 0}}, {2.0f, {0, 0, 40}}}};
   CHECK(near(animation::evaluate(track, -1.0f), {0, 0, 0}));  // before the first key: its value
   CHECK(near(animation::evaluate(track, 0.5f), {0, 0, 10}));
   CHECK(near(animation::evaluate(track, 9.0f), {0, 0, 40}));  // after the last key: its value
   track.interpolation = Interpolation::Smooth;
   CHECK(near(animation::evaluate(track, 0.5f), {0, 0, 40.0f * 0.15625f}));  // smoothstep(0.25)
   track.interpolation = Interpolation::Step;
   CHECK(near(animation::evaluate(track, 1.9f), {0, 0, 0}));

   Animation looping;
   looping.duration = 2.0f;
   CHECK(std::abs(animation::sceneTime(looping, 5.5f) - 1.5f) < tolerance);
   looping.loop = false;
   CHECK(std::abs(animation::sceneTime(looping, 5.5f) - 2.0f) < tolerance);
}

TEST_CASE(skeletonJointTurnsTheBallsBelowIt)
{
   // turning the middle ball's joint 90 degrees about Y swings the tip from above it to its side; the root stays
   std::vector<SkeletonBall> balls = {{{0, 0, 0}, 8, -1}, {{0, 0, 20}, 6, 0}, {{0, 0, 40}, 4, 1}};
   balls[1].rotation_degrees = {0, 90, 0};
   const auto shown = skeleton::posed(balls);
   CHECK(near(shown[0].position, {0, 0, 0}));
   CHECK(near(shown[1].position, {0, 0, 20}));
   CHECK(near(shown[2].position, {20, 0, 20}));
   // moving a posed ball stores the position that puts it there
   CHECK(near(skeleton::restPosition(balls, 2, {20, 0, 20}), {0, 0, 40}));
   CHECK(skeleton::links(shown).size() == skeleton::linkBalls(balls).size());
   // a quarter turn reads back as the same angles, not as another way of writing it (keys would swing the long way)
   CHECK(near(skeleton::eulerDegrees(skeleton::rotationMatrix({0, 90, 0}), {0, 80, 0}), {0, 90, 0}));
   CHECK(near(skeleton::eulerDegrees(skeleton::rotationMatrix({20, 30, 170}), {20, 30, 160}), {20, 30, 170}));
}

TEST_CASE(animationIsSavedAndApplied)
{
   const auto library = embeddedLibrary();
   Scene scene = animatedScene(library);
   scene.find(2)->shape.balls[2].rotation_degrees = {10, 0, 0};
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   CHECK(loaded.animation == scene.animation);
   CHECK(loaded.find(2)->shape.balls == scene.find(2)->shape.balls);

   animation::apply(loaded, library, 1.0f);
   CHECK(near(loaded.find(1)->transform.position, {0, 0, 20}));
   CHECK(std::abs(loaded.find(1)->shape.values[0].x - 12.0f) < tolerance);
   CHECK(near(loaded.find(2)->shape.balls[1].rotation_degrees, {0, 45, 0}));
   CHECK(animation::checkTarget(loaded, library, 1, "shape.no_such_value").size() > 0);
   CHECK(animation::checkTarget(loaded, library, 2, "pose.2").empty());
}

TEST_CASE(animatedShadertoyExportPlaysWithTime)
{
   // keys change the export; a scene whose keys are gone exports exactly like one that never had any. Whether the
   // animated code compiles and moves is left to tools/check_glsl.py (it compiles the dump) and render checks.
   const auto library = embeddedLibrary();
   const Scene scene = animatedScene(library);
   const auto animated = exportShadertoy(scene, library, ShadertoyOptions{});
   dumpForValidation("animated_shadertoy.glsl", animated);

   Scene still = scene;
   still.animation.tracks.clear();
   Scene plain = scene;
   plain.animation = Animation{};
   const auto unkeyed = exportShadertoy(still, library, ShadertoyOptions{});
   CHECK(animated != unkeyed);
   CHECK(unkeyed == exportShadertoy(plain, library, ShadertoyOptions{}));
}

TEST_CASE(animatedExportIgnoresTheBoxesOfMovingParts)
{
   // boxes are measured with the scene standing still; skipping a moving part by one would cut it off elsewhere
   const auto library = embeddedLibrary();
   Scene scene = animatedScene(library);
   const int still = scene.insert(scene.makeShape(*library.find("box"), *library.find("union")), root_id, 2);
   scene.find(still)->transform.position = glm::vec3(60.0f, 0.0f, 0.0f);
   const int ball = scene.root().children[0].id;
   const int arm = scene.root().children[1].id;
   const Bounds near_origin{glm::vec3(-10.0f), glm::vec3(10.0f)};
   const ObjectBoundsMap still_only{{still, {glm::vec3(50.0f, -10.0f, -10.0f), glm::vec3(70.0f, 10.0f, 10.0f)}}};
   ObjectBoundsMap all = still_only;
   all.emplace(ball, near_origin);
   all.emplace(arm, near_origin);

   const auto with_all = exportShadertoy(scene, library, ShadertoyOptions{}, &all);
   CHECK(with_all == exportShadertoy(scene, library, ShadertoyOptions{}, &still_only));
   CHECK(with_all != exportShadertoy(scene, library, ShadertoyOptions{}));
}
