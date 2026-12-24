#include <cmath>

#include <glm/geometric.hpp>

#include "check.h"
#include "core/curverepeat.h"
#include "core/curvetube.h"
#include "core/nodelibrary.h"

TEST_CASE(curveTubeFollowsAJitteryStrokeAndTapers)
{
   // a hand-drawn stroke along X from 0 to 60 mm, wobbling half a millimetre up and down at every sample
   std::vector<glm::vec3> stroke;
   for (int i = 0; i <= 120; ++i)
   {
      stroke.emplace_back(0.5f * static_cast<float>(i), 0.0f, ((i % 2) == 0) ? 0.5f : -0.5f);
   }
   curvetube::Settings settings;
   settings.radius = 3.0f;
   settings.end_scale = 0.25f;
   const auto balls = curvetube::balls(stroke, settings);

   // one chain, each ball about its own radius from the next, so the thin end stays round
   CHECK(balls.size() >= 33);
   CHECK(balls.size() <= 42);
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      CHECK(balls[i].parent == static_cast<int>(i) - 1);
      if (i > 0)
      {
         CHECK(glm::distance(balls[i].position, balls[i - 1].position) <= 1.1f * balls[i - 1].radius);
      }
   }
   // it starts and ends where the stroke does, tapering from 3 mm to 0.75 mm
   CHECK(std::abs(balls.front().position.x) < 1e-3f);
   CHECK(std::abs(balls.back().position.x - 60.0f) < 1e-3f);
   CHECK(std::abs(balls.front().radius - 3.0f) < 1e-3f);
   CHECK(std::abs(balls.back().radius - 0.75f) < 1e-3f);
   // the wobble is smoothed out inside the stroke
   for (std::size_t i = 1; i + 1 < balls.size(); ++i)
   {
      CHECK(std::abs(balls[i].position.z) < 0.3f);
   }
   // a stroke too long for the ball limit gets its balls spread wider instead of being cut short
   const auto long_tube = curvetube::balls({{0, 0, 0}, {1000, 0, 0}}, settings);
   CHECK(static_cast<int>(long_tube.size()) <= max_skeleton_balls);
   CHECK(std::abs(long_tube.back().position.x - 1000.0f) < 1e-2f);
}

// Repeat along a curve: copies of a part stand on a sloped surface one after another, turned along the stroke, and
// keep the part's own turn on top. They are ordinary objects in a new group.
TEST_CASE(repeatAlongCurvePlacesTurnedCopiesOnTheSurface)
{
   NodeLibrary library;
   library.loadEmbedded();
   const NodeType* box = library.find("box");
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   Scene scene;
   SceneObject part = scene.makeShape(*box, *add);
   part.transform.position = glm::vec3(100.0f, 0.0f, 0.0f);
   part.transform.rotation_degrees = glm::vec3(0.0f, 0.0f, 90.0f);
   const int part_id = scene.insert(std::move(part), 0, 0);

   // a stroke 40 mm along Y on a surface tilted 45 degrees about Y (normal between +X and +Z)
   const glm::vec3 normal = glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f));
   std::vector<glm::vec3> stroke;
   std::vector<glm::vec3> normals;
   for (int i = 0; i <= 80; ++i)
   {
      stroke.emplace_back(0.0f, 0.5f * static_cast<float>(i), 0.0f);
      normals.push_back(normal);
   }
   curverepeat::Settings settings;
   settings.spacing = 10.0f;
   settings.lift = 2.0f;
   const auto places = curverepeat::placements(stroke, normals, settings);
   CHECK(places.size() == 5);  // at 0, 10, 20, 30 and 40 mm
   for (std::size_t i = 0; i < places.size(); ++i)
   {
      CHECK(glm::distance(places[i].position, glm::vec3(0.0f, 10.0f * static_cast<float>(i), 0.0f) + 2.0f * normal) < 0.05f);
      CHECK(glm::distance(places[i].axes[0], glm::vec3(0.0f, 1.0f, 0.0f)) < 1e-3f);  // X along the stroke
      CHECK(glm::distance(places[i].axes[2], normal) < 1e-3f);                       // Z out of the surface
   }

   const int group_id = curverepeat::repeat(scene, part_id, places, *add);
   const SceneObject* group = scene.find(group_id);
   CHECK(group != nullptr);
   if (group == nullptr)
   {
      return;
   }
   CHECK(group->children.size() == places.size());
   CHECK(scene.find(part_id) != nullptr);  // the part itself stays
   const SceneObject& second = group->children[1];
   const glm::mat4 world = scene.worldMatrix(second.id);
   CHECK(glm::distance(glm::vec3(world[3]), places[1].position) < 1e-3f);
   // the part was turned 90 degrees about Z, so its own X points along the placement's Y
   CHECK(glm::distance(glm::normalize(glm::vec3(world[0])), places[1].axes[1]) < 1e-3f);
   CHECK(glm::distance(glm::normalize(glm::vec3(world[2])), normal) < 1e-3f);

   // a stroke that would need hundreds of copies gets them spread wider, still from start to end
   std::vector<glm::vec3> long_stroke{glm::vec3(0.0f), glm::vec3(0.0f, 2000.0f, 0.0f)};
   const auto spread = curverepeat::placements(long_stroke, {}, settings);
   CHECK(static_cast<int>(spread.size()) <= curverepeat::max_copies);
   CHECK(spread.back().position.y > 1900.0f);
}
