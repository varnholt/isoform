#include "core/camerashot.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <iterator>

std::optional<ShotCamera> cameraAt(const std::vector<CameraKey>& keys, float time)
{
   if (keys.empty())
   {
      return std::nullopt;
   }
   const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const CameraKey& key) { return t < key.time; });
   if (next == keys.begin())
   {
      return keys.front().camera;
   }
   const auto& from = *std::prev(next);
   if ((next == keys.end()) || next->cut || (next->time <= from.time))
   {
      return from.camera;
   }
   auto share = (time - from.time) / (next->time - from.time);
   if (from.smooth)
   {
      share = share * share * (3.0f - 2.0f * share);
   }
   const auto& a = from.camera;
   const auto& b = next->camera;
   return ShotCamera{
      glm::mix(a.eye, b.eye, share),
      glm::mix(a.target, b.target, share),
      glm::mix(a.horizontal_degrees, b.horizontal_degrees, share),
      glm::mix(a.roll_degrees, b.roll_degrees, share),
      glm::mix(a.lens_radius_mm, b.lens_radius_mm, share),
      glm::mix(a.focus_mm, b.focus_mm, share)
   };
}

ShotCamera placeInPicture(const ShotCamera& camera, const glm::vec3& point, const glm::vec2& place, std::optional<float> horizon)
{
   // tangents of half the angle of view across and up the picture
   const float across = std::tan(0.5f * glm::radians(camera.horizontal_degrees));
   const glm::vec2 half_view{across, across / shot_aspect};
   const glm::vec3 looking = glm::normalize(camera.target - camera.eye);
   const float rise = horizon ? -std::atan((1.0f - 2.0f * *horizon) * half_view.y) : std::asin(glm::clamp(looking.z, -1.0f, 1.0f));

   // the ray through the place, relative to where the camera heads: x ahead and y to the right along the ground, z up
   const glm::vec2 offset = glm::vec2(2.0f * place.x - 1.0f, 1.0f - 2.0f * place.y) * half_view;
   const glm::vec3 ray{std::cos(rise) - offset.y * std::sin(rise), offset.x, std::sin(rise) + offset.y * std::cos(rise)};

   // the camera stays on its side of the point, so only the heading makes up for the place across the picture
   const glm::vec3 to_point = point - camera.eye;
   const bool overhead = glm::length(glm::vec2(to_point)) < 1.0e-3f * glm::length(to_point);
   const glm::vec2 bearing = overhead ? glm::vec2(looking) : glm::vec2(to_point);
   const float heading = std::atan2(bearing.y, bearing.x) + std::atan2(ray.y, ray.x);
   const glm::vec2 ahead{std::cos(heading), std::sin(heading)};
   const glm::vec2 right{ahead.y, -ahead.x};

   const float depth = glm::length(to_point) / glm::length(ray);  // along the direction the camera looks
   const glm::vec3 forward{ahead * std::cos(rise), std::sin(rise)};
   ShotCamera placed = camera;
   placed.eye = point - depth * glm::vec3(ahead * ray.x + right * ray.y, ray.z);
   placed.target = placed.eye + depth * forward;
   placed.roll_degrees = 0.0f;
   return placed;
}
