#include "core/camerashot.h"

#include <algorithm>
#include <glm/common.hpp>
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
