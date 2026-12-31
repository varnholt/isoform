#ifndef CAMERASHOT_H
#define CAMERASHOT_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <vector>

#include "core/sky.h"
#include "core/water.h"

/// \brief where a picture is taken from and through which lens.
struct ShotCamera
{
   glm::vec3 eye{0.0f, -1000.0f, 300.0f};
   glm::vec3 target{0.0f};
   float horizontal_degrees = 50.0f;  //!< angle of view across the picture
   float roll_degrees = 0.0f;         //!< tilts the picture clockwise
   float lens_radius_mm = 0.0f;       //!< opening of the lens: larger blurs more in front of and behind the focus
   float focus_mm = 0.0f;             //!< distance that is in focus; 0 focuses on the target

   bool operator==(const ShotCamera&) const = default;
};

/// \brief width over height of the pictures a ShotCamera takes.
constexpr float shot_aspect = 16.0f / 9.0f;

/// \brief the camera at one moment of the animation.
struct CameraKey
{
   float time = 0.0f;  //!< seconds from the start
   ShotCamera camera;
   bool cut = false;     //!< a new shot starts here: the camera before it does not travel towards this key
   bool smooth = false;  //!< eases out of this key and into the next instead of moving at an even speed

   bool operator==(const CameraKey&) const = default;
};

/// \brief a bright light that glares in the lens.
struct LensFlare
{
   glm::vec3 position{0.0f};
   glm::vec3 color{1.0f};
   float strength = 1.0f;
   glm::vec3 direction{0.0f};  //!< the lamp shines this way and only glares when it faces the camera; 0: always

   bool operator==(const LensFlare&) const = default;
};

/// \brief how high quality pictures of a scene are exposed.
struct PictureLook
{
   float exposure = 1.0f;        //!< brightness of the picture
   float vignette = 0.0f;        //!< how much darker the corners get, 0..0.5
   glm::vec3 haze_color{0.0f};   //!< light the air itself adds
   float haze_per_meter = 0.0f;  //!< how thick the air is; 0 for clear
   float shutter = 0.0f;         //!< seconds the shutter stays open, which blurs what the animation moves
   std::vector<LensFlare> flares;
   Sky sky;               //!< also shown by the live view
   Water water;           //!< also shown by the live view
   bool denoise = false;  //!< removes the grain that is left when the picture is done

   bool operator==(const PictureLook&) const = default;
};

/// \brief returns the camera at a scene time from keys sorted by time: the first key's before it, the last key's after
/// it, nothing without keys.
std::optional<ShotCamera> cameraAt(const std::vector<CameraKey>& keys, float time);

/// \brief returns the camera moved and turned so that a point shows at a place in the picture, from the same distance and
/// the same side as before. The picture is level afterwards (no roll) and keeps its angle of view.
/// \param place 0..1 across and down from the picture's top left corner
/// \param horizon how far down the picture the horizon lies, 0..1; empty to look as steeply as before
ShotCamera placeInPicture(const ShotCamera& camera, const glm::vec3& point, const glm::vec2& place, std::optional<float> horizon);

#endif  // CAMERASHOT_H
