#include "editor/orbitcamera.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat3x3.hpp>

namespace
{
constexpr float default_yaw_degrees = -60.0f;
constexpr float default_pitch_degrees = 28.0f;
constexpr float straight_up_degrees = 90.0f;
constexpr float min_distance_mm = 0.5f;
constexpr float max_distance_mm = 1.0e6f;
// Clip planes relative to the distance, so close-ups and whole-room views both keep depth precision.
constexpr float near_share = 0.01f;
constexpr float min_near_mm = 0.05f;
constexpr float far_factor = 100.0f;
constexpr float far_extra_mm = 10000.0f;
// Orthographic views place the eye far behind the target, so nothing in front of it is clipped.
constexpr float ortho_back_factor = 10.0f;
constexpr float min_ortho_back_mm = 2000.0f;
constexpr float frame_margin = 1.15f;
// keepNear: the target stays within this many model sizes of the model, the eye within this many sizes of the target
constexpr float max_target_offset_sizes = 2.0f;
constexpr float max_distance_sizes = 20.0f;
constexpr float min_model_size_mm = 1.0f;
// an orthographic eye sits this far beyond the model's reach
constexpr float ortho_reach_margin = 1.2f;
constexpr float ortho_reach_extra_mm = 10.0f;

glm::vec3 directionFor(float yaw_degrees, float pitch_degrees)
{
   const float yaw = glm::radians(yaw_degrees);
   const float pitch = glm::radians(pitch_degrees);
   return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}

glm::vec3 rightFor(float yaw_degrees)
{
   const float yaw = glm::radians(yaw_degrees);
   return {-std::sin(yaw), std::cos(yaw), 0.0f};
}

// Columns: right, up, and the direction from the target to the eye.
glm::mat3 basisFor(float yaw_degrees, float pitch_degrees)
{
   const glm::vec3 direction = directionFor(yaw_degrees, pitch_degrees);
   const glm::vec3 right = rightFor(yaw_degrees);
   return {right, glm::cross(right, -direction), direction};
}
}  // namespace

ViewportCamera OrbitCamera::viewportCamera(float aspect) const
{
   ViewportCamera camera;
   camera.orthographic = isOrthographic();
   if (camera.orthographic)
   {
      const float back = (scene_reach_mm > 0.0f) ? (scene_reach_mm * ortho_reach_margin + ortho_reach_extra_mm)
                                                 : std::max(distance * ortho_back_factor, min_ortho_back_mm);
      const float half_height = distance * std::tan(glm::radians(fov_degrees) * 0.5f);
      const float half_width = half_height * aspect;
      camera.position = target - forward() * back;
      camera.view = glm::lookAt(camera.position, target, up());
      camera.projection = glm::ortho(-half_width, half_width, -half_height, half_height, min_near_mm, back * 2.0f);
   }
   else
   {
      camera.position = eye();
      camera.view = glm::lookAt(camera.position, target, up());
      const float near_plane = std::max(distance * near_share, min_near_mm);
      camera.projection = glm::perspective(glm::radians(fov_degrees), aspect, near_plane, distance * far_factor + far_extra_mm);
   }
   return camera;
}

glm::vec3 OrbitCamera::eye() const
{
   return target + directionFor(yaw_degrees, pitch_degrees) * distance;
}

glm::vec3 OrbitCamera::right() const
{
   return rightFor(yaw_degrees);
}

glm::vec3 OrbitCamera::up() const
{
   return glm::cross(right(), forward());
}

glm::vec3 OrbitCamera::forward() const
{
   return -directionFor(yaw_degrees, pitch_degrees);
}

float OrbitCamera::millimetresPerPixel(float viewport_height) const
{
   return 2.0f * distance * std::tan(glm::radians(fov_degrees) * 0.5f) / std::max(viewport_height, 1.0f);
}

void OrbitCamera::orbit(const glm::vec3& pivot, float yaw_delta, float pitch_delta)
{
   const glm::mat3 before = basisFor(yaw_degrees, pitch_degrees);
   yaw_degrees = std::fmod(yaw_degrees + yaw_delta, 360.0f);
   pitch_degrees = std::clamp(pitch_degrees + pitch_delta, -straight_up_degrees, straight_up_degrees);
   const glm::mat3 after = basisFor(yaw_degrees, pitch_degrees);
   // The target turns around the pivot with the view, so the pivot stays where it is on screen.
   target = pivot + (after * glm::transpose(before)) * (target - pivot);
   if (preset != ViewPreset::Perspective)
   {
      preset = ViewPreset::User;
   }
}

void OrbitCamera::pan(const glm::vec2& pixels, float viewport_height)
{
   const float scale = millimetresPerPixel(viewport_height);
   target += (-right() * pixels.x + up() * pixels.y) * scale;
}

void OrbitCamera::zoom(float factor, const glm::vec2& cursor, float viewport_height)
{
   const float scale = millimetresPerPixel(viewport_height);
   const glm::vec3 anchor = target + (right() * cursor.x - up() * cursor.y) * scale;
   const float new_distance = std::clamp(distance * factor, min_distance_mm, max_distance_mm);
   const float applied = new_distance / distance;
   distance = new_distance;
   target = anchor + (target - anchor) * applied;
}

void OrbitCamera::setPreset(ViewPreset view)
{
   preset = view;
   switch (view)
   {
      case ViewPreset::Perspective:
      case ViewPreset::User:
         if (std::abs(pitch_degrees) >= straight_up_degrees)
         {
            yaw_degrees = default_yaw_degrees;
            pitch_degrees = default_pitch_degrees;
         }
         break;
      case ViewPreset::Top:
         yaw_degrees = -straight_up_degrees;
         pitch_degrees = straight_up_degrees;
         break;
      case ViewPreset::Bottom:
         yaw_degrees = -straight_up_degrees;
         pitch_degrees = -straight_up_degrees;
         break;
      case ViewPreset::Front:
         yaw_degrees = -straight_up_degrees;
         pitch_degrees = 0.0f;
         break;
      case ViewPreset::Left:
         yaw_degrees = 2.0f * straight_up_degrees;
         pitch_degrees = 0.0f;
         break;
   }
}

bool OrbitCamera::isOrthographic() const
{
   return preset != ViewPreset::Perspective;
}

ShotCamera OrbitCamera::shotCamera(float viewport_aspect) const
{
   // the frame is as wide as the viewport, or in a wide viewport as high
   const float half_width = std::tan(glm::radians(fov_degrees) * 0.5f) * std::min(viewport_aspect, shot_aspect);
   ShotCamera shot;
   shot.eye = eye();
   shot.target = target;
   shot.horizontal_degrees = glm::degrees(2.0f * std::atan(half_width));
   return shot;
}

void OrbitCamera::lookThrough(const ShotCamera& shot, float viewport_aspect, const glm::vec3& subject)
{
   const glm::vec3 looking = glm::normalize(shot.target - shot.eye);
   const float depth = glm::dot(subject - shot.eye, looking);
   preset = ViewPreset::Perspective;
   yaw_degrees = glm::degrees(std::atan2(-looking.y, -looking.x));
   pitch_degrees = glm::degrees(std::asin(glm::clamp(-looking.z, -1.0f, 1.0f)));
   distance = std::clamp((depth > 0.0f) ? depth : glm::length(shot.target - shot.eye), min_distance_mm, max_distance_mm);
   target = shot.eye + looking * distance;
   const float half_height = std::tan(glm::radians(shot.horizontal_degrees) * 0.5f) / std::min(viewport_aspect, shot_aspect);
   fov_degrees = glm::degrees(2.0f * std::atan(half_height));
}

void OrbitCamera::frame(const glm::vec3& center, float radius)
{
   target = center;
   const float half_fov = glm::radians(fov_degrees) * 0.5f;
   distance = std::clamp(radius * frame_margin / std::sin(half_fov), min_distance_mm, max_distance_mm);
}

void OrbitCamera::keepNear(const Bounds& box)
{
   const glm::vec3 center = (box.min + box.max) * 0.5f;
   const float size = std::max(glm::length(box.max - box.min), min_model_size_mm);
   const bool broken = !std::isfinite(distance) || !std::isfinite(yaw_degrees) || !std::isfinite(pitch_degrees) ||
                       !std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z);
   if (broken)
   {
      yaw_degrees = std::isfinite(yaw_degrees) ? yaw_degrees : default_yaw_degrees;
      pitch_degrees = std::isfinite(pitch_degrees) ? pitch_degrees : default_pitch_degrees;
      frame(center, 0.5f * size);
   }
   const glm::vec3 slack(max_target_offset_sizes * size);
   target = glm::clamp(target, box.min - slack, box.max + slack);
   distance = std::min(distance, max_distance_sizes * size);

   // the farthest corner of the box seen from the target
   const glm::vec3 farthest = glm::max(glm::abs(box.min - target), glm::abs(box.max - target));
   scene_reach_mm = glm::length(farthest);
}

const char* presetName(ViewPreset preset)
{
   switch (preset)
   {
      case ViewPreset::Perspective:
         return "Perspective";
      case ViewPreset::User:
         return "Orthographic";
      case ViewPreset::Top:
         return "Top";
      case ViewPreset::Bottom:
         return "Bottom";
      case ViewPreset::Front:
         return "Front";
      case ViewPreset::Left:
         return "Left";
   }
   return "";
}
