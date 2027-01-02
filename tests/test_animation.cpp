#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glm/geometric.hpp>
#include <regex>

#include "check.h"
#include "core/animation.h"
#include "core/scenejson.h"
#include "core/shadertoyexport.h"
#include "core/skeleton.h"
#include "shadertesthelpers.h"

namespace
{
constexpr auto root_id = 0;
constexpr auto tolerance = 1e-3f;

bool near(const glm::vec3& a, const glm::vec3& b)
{
   return glm::length(a - b) < tolerance;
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

TEST_CASE(cameraShotsAndPictureSettingsAreSaved)
{
   const auto library = embeddedLibrary();
   Scene scene;
   const ShotCamera first{{1, 2, 3}, {4, 5, 6}, 60.0f, 5.0f, 12.0f, 900.0f};
   scene.animation.camera = {{0.0f, first, false, true}, {2.0f, ShotCamera{}, true, false}};
   scene.picture = {1.5f, 0.25f, {0.1f, 0.2f, 0.3f}, 0.01f, 0.02f, {{{7, 8, 9}, {1, 0, 0}, 0.5f, {0, -1, 0}}}};
   scene.picture.denoise = true;
   scene.picture.sky = {true, 120.0f, 25.0f, 1.5f, 0.4f, 0.6f, 3.5f, 200.0f, 0.7f, 0.8f, 0.3f, 0.9f};
   scene.picture.water = {true, -5.0f, 12.0f, 800.0f, 45.0f, {0.1f, 0.5f, 0.6f}, 900.0f, 30.0f, 15.0f};
   auto& water = scene.picture.water;
   water.wave_stretch = 3.0f;
   water.stretch_turn_degrees = 20.0f;
   water.breaker_height = 9.0f;
   water.breaker_distance = 700.0f;
   water.breaker_gaps = 0.3f;
   water.breaker_lines = 2;
   water.deep_color = {0.0f, 0.1f, 0.3f};
   water.deep_depth = 400.0f;
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   CHECK(loaded.animation.camera == scene.animation.camera);
   CHECK(loaded.picture == scene.picture);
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

TEST_CASE(lightsMaterialsAndSwitchesCanBeAnimated)
{
   // the editor applies them at the shown time; the export of a scene with a moving, colour-changing light is dumped
   // so tools/check_glsl.py compiles it
   const auto library = embeddedLibrary();
   Scene scene;
   const int ball = scene.insert(scene.makeShape(*library.find("sphere"), *library.find("union")), root_id, 0);
   MaterialLayer rust = basicMaterial(library, {0.5f, 0.2f, 0.1f}, 0.9f, 0.0f);
   rust.mask = NodeInstance::fromType(*library.find("cavities"));
   scene.find(ball)->material = {basicMaterial(library, {1, 0, 0}, 0.5f, 0.0f), rust};
   const int lamp = scene.insert(scene.makeLight(LightType::Spot), root_id, 1);
   Animation& animation = scene.animation;
   animation::setKey(animation, ball, "material.0.color", 0.0f, {1, 0, 0}, Interpolation::Linear);
   animation::setKey(animation, ball, "material.0.color", 2.0f, {0, 0, 1}, Interpolation::Linear);
   animation::setKey(animation, ball, "shape.base_to_pivot", 0.0f, glm::vec3(0.0f), Interpolation::Linear);
   animation::setKey(animation, ball, "shape.base_to_pivot", 2.0f, glm::vec3(1.0f), Interpolation::Linear);
   animation::setKey(animation, lamp, "position", 0.0f, {0, 0, 50}, Interpolation::Linear);
   animation::setKey(animation, lamp, "position", 2.0f, {50, 0, 50}, Interpolation::Linear);
   animation::setKey(animation, lamp, "light.color", 2.0f, glm::vec3(0.0f), Interpolation::Linear);
   animation::setKey(animation, lamp, "light.intensity", 0.0f, glm::vec3(1.0f), Interpolation::Linear);
   animation::setKey(animation, lamp, "light.intensity", 2.0f, glm::vec3(3.0f), Interpolation::Linear);
   animation::setKey(animation, lamp, "light.hotspot", 2.0f, glm::vec3(80.0f), Interpolation::Linear);
   animation::setKey(animation, ball, "material.1.amount", 0.0f, glm::vec3(0.0f), Interpolation::Linear);
   animation::setKey(animation, ball, "material.1.amount", 2.0f, glm::vec3(2.0f), Interpolation::Linear);
   animation::setKey(animation, ball, "material.1.mask.width", 2.0f, glm::vec3(8.0f), Interpolation::Linear);

   animation::apply(scene, library, 1.5f);
   SceneObject& object = *scene.find(ball);
   CHECK(near(*animation::targetValue(object, "material.0.color", library), {0.25f, 0, 0.75f}));
   CHECK(animation::targetValue(object, "shape.base_to_pivot", library)->x == 1.0f);  // on from halfway
   CHECK(near(scene.find(lamp)->light.color, glm::vec3(0.0f)));
   CHECK(animation::checkTarget(scene, library, lamp, "light.color").empty());
   const Light& light = scene.find(lamp)->light;
   CHECK(std::abs(light.intensity - 2.5f) < 1e-4f);
   CHECK(light.falloff_degrees > light.hotspot_degrees);  // the cone stays whole when the hotspot grows past it
   CHECK(object.material[1].amount == 1.0f);              // held at full cover
   CHECK(object.material[1].mask.values[0].x == 8.0f);

   dumpForValidation("animated_lights_shadertoy.glsl", exportShadertoy(scene, library, ShadertoyOptions{}));
}

TEST_CASE(pathTracedShadertoyIsCompleteWithoutTheProgram)
{
   const auto library = embeddedLibrary();
   Scene scene = animatedScene(library);
   ShadertoyOptions options;
   options.lens_radius_mm = 3.0f;
   const auto plain = exportPathTracedShadertoy(scene, library, options);
   CHECK(plain.has_value());
   dumpForValidation("path_traced_shadertoy.glsl", plain->buffer_a);
   dumpForValidation("path_traced_image_shadertoy.glsl", plain->image);
   CHECK(plain->buffer_a.find("uniform ") == std::string::npos);  // nobody would set them
   const std::regex program_value("\\bu_\\w+");                   // has to be a constant in the exported code
   for (std::sregex_iterator it(plain->buffer_a.begin(), plain->buffer_a.end(), program_value), end; it != end; ++it)
   {
      CHECK(plain->buffer_a.find(" " + it->str() + " = ") != std::string::npos);
   }
   CHECK(plain->buffer_a.find("https://github.com/varnholt/isoform") != std::string::npos);

   scene.picture.sky.enabled = true;
   dumpForValidation("path_traced_sky_shadertoy.glsl", exportPathTracedShadertoy(scene, library, options)->buffer_a);
   scene.picture.water.enabled = true;
   CHECK(!exportPathTracedShadertoy(scene, library, options));
}
