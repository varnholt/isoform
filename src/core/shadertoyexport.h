#ifndef SHADERTOYEXPORT_H
#define SHADERTOYEXPORT_H

#include <filesystem>
#include <glm/vec3.hpp>
#include <optional>
#include <string>

#include "core/bounds.h"
#include "core/scene.h"

/// \brief settings for a Shadertoy export.
struct ShadertoyOptions
{
   static constexpr float default_view_degrees = 53.1301f;

   glm::vec3 camera_target{0.0f};   //!< millimetres, world space (Z up)
   float camera_distance = 150.0f;  //!< millimetres
   float camera_yaw_degrees = 35.0f;
   float camera_pitch_degrees = 25.0f;
   float view_degrees = default_view_degrees;  //!< angle of view from the bottom to the top of the picture
   bool orbit_with_mouse = true;               //!< dragging in Shadertoy orbits the camera
   bool auto_rotate = false;                   //!< camera turns slowly with iTime
   int antialiasing = 1;                       //!< samples per pixel side (1 = off, 2 = 4 samples)
   bool ground_shadow = true;                  //!< draws a floor at Z = 0 that catches shadows
   float lens_radius_mm = 0.0f;                //!< opening of the lens, path traced only; 0 keeps everything sharp
   float focus_mm = 0.0f;                      //!< distance that is in focus, path traced only
};

/// \brief the two tabs of a path traced Shadertoy; both read Buffer A on iChannel0.
struct PathTracedShadertoy
{
   std::string buffer_a;
   std::string image;
};

/// \brief points the export's camera like a picture camera. Shadertoy then shows what a 16 to 9
/// picture from that camera shows; its roll is left out, and only the
/// path traced form shows its lens blur.
void lookThrough(ShadertoyOptions& options, const ShotCamera& camera);

/// \brief returns a complete single-tab Shadertoy shader (mainImage) with the scene baked in.
/// The renderer part comes from shaders/shading.glsl, the same code the viewport uses.
/// \param bounds measured object boxes, as the viewport has them: far parts are skipped, and Twist or Taper do not
/// darken the soft shadows far from the part (see generateSceneCode)
std::string
exportShadertoy(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds = nullptr);

/// \brief returns a Shadertoy that follows light like the high quality pictures (shaders/pathtrace.glsl): the picture gets
/// cleaner while it runs. It shows an animated scene at its start, and no haze, lens flares or floor.
/// \return nothing for a scene with water, whose light paths Shadertoy's compilers cannot take
std::optional<PathTracedShadertoy> exportPathTracedShadertoy(
   const Scene& scene,
   const NodeLibrary& library,
   const ShadertoyOptions& options,
   const ObjectBoundsMap* bounds = nullptr
);

/// \brief where the Image tab goes when Buffer A is saved as this file: beside it, with _image added to the name.
std::filesystem::path imageTabPath(const std::filesystem::path& buffer_path);

#endif  // SHADERTOYEXPORT_H
