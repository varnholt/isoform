#include "check.h"
#include "core/cameraguides.h"
#include "core/camerashot.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace
{
CameraKey keyAt(float time, float x, bool cut = false)
{
   CameraKey key;
   key.time = time;
   key.camera.eye = {x, 0.0f, 0.0f};
   key.cut = cut;
   return key;
}

cameraguides::PictureView viewOf(const ShotCamera& camera)
{
   const float vertical = 2.0f * std::atan(std::tan(0.5f * glm::radians(camera.horizontal_degrees)) / shot_aspect);
   return {
      glm::lookAt(camera.eye, camera.target, glm::vec3(0.0f, 0.0f, 1.0f)),
      glm::perspective(vertical, shot_aspect, 1.0f, 1.0e7f),
      shot_aspect
   };
}

// where a point shows, 0..1 across and down
glm::vec2 placeOf(const ShotCamera& camera, const glm::vec3& point)
{
   const auto view = viewOf(camera);
   const glm::vec4 clip = view.projection * view.view * glm::vec4(point, 1.0f);
   return {0.5f + 0.5f * clip.x / clip.w, 0.5f - 0.5f * clip.y / clip.w};
}
}  // namespace

TEST_CASE(camera_moves_evenly_between_keys_and_holds_outside_them)
{
   const std::vector<CameraKey> keys{keyAt(1.0f, 10.0f), keyAt(3.0f, 30.0f)};
   CHECK(cameraAt(keys, 0.0f)->eye.x == 10.0f);
   CHECK(cameraAt(keys, 2.0f)->eye.x == 20.0f);
   CHECK(cameraAt(keys, 9.0f)->eye.x == 30.0f);
   CHECK(!cameraAt({}, 0.0f).has_value());
}

TEST_CASE(camera_does_not_travel_across_a_cut)
{
   const std::vector<CameraKey> keys{keyAt(0.0f, 10.0f), keyAt(2.0f, 90.0f, true)};
   CHECK(cameraAt(keys, 1.9f)->eye.x == 10.0f);
   CHECK(cameraAt(keys, 2.0f)->eye.x == 90.0f);
}

TEST_CASE(placing_an_object_moves_it_to_the_crossing_and_the_horizon_to_its_line)
{
   const ShotCamera start{{900.0f, -1400.0f, 700.0f}, {0.0f, 50.0f, 100.0f}, 55.0f, 12.0f};
   const glm::vec3 object{200.0f, 300.0f, 150.0f};
   for (const auto corner : {PictureCorner::LowerLeft, PictureCorner::LowerRight, PictureCorner::UpperLeft, PictureCorner::UpperRight})
   {
      for (const auto line : {HorizonLine::Upper, HorizonLine::Lower, HorizonLine::Keep})
      {
         const auto placed = placeInPicture(start, object, cameraguides::crossingAt(corner), cameraguides::horizonAt(line));
         CHECK(glm::distance(placeOf(placed, object), cameraguides::crossingAt(corner)) < 1.0e-3f);
         CHECK(std::abs(glm::distance(placed.eye, object) - glm::distance(start.eye, object)) < 0.1f);
         if (const auto horizon = cameraguides::horizonAt(line))
         {
            const glm::vec3 far_away = placed.eye + 1.0e6f * glm::normalize(glm::vec3(glm::vec2(placed.target - placed.eye), 0.0f));
            CHECK(std::abs(placeOf(placed, far_away).y - *horizon) < 1.0e-3f);
         }
      }
   }
}

TEST_CASE(the_ruler_looks_as_long_as_it_would_beside_the_object)
{
   const ShotCamera camera{{0.0f, -3000.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 60.0f};
   const auto strokes = cameraguides::sizeReferenceLines(SizeReference::Bar, viewOf(camera), {glm::vec3(-100.0f), glm::vec3(100.0f)});
   CHECK(!strokes.empty());
   const auto [low, high] = std::ranges::minmax(strokes.front(), {}, &glm::vec2::y);
   const float metre = placeOf(camera, {0.0f, 0.0f, 0.0f}).y - placeOf(camera, {0.0f, 0.0f, 1000.0f}).y;
   CHECK(std::abs((high.y - low.y) - metre) < 1.0e-3f);
}
