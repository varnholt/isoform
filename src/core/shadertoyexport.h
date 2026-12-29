#ifndef SHADERTOYEXPORT_H
#define SHADERTOYEXPORT_H

#include <glm/vec3.hpp>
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
};

/// \brief points the export's camera like a picture camera. A square picture from that camera fits the height of the
/// Shadertoy view; its roll and its lens blur are left out.
void lookThrough(ShadertoyOptions& options, const ShotCamera& camera);

/// \brief returns a complete single-tab Shadertoy shader (mainImage) with the scene baked in.
/// The renderer part comes from shaders/shading.glsl, the same code the viewport uses.
/// \param bounds measured object boxes, as the viewport has them: far parts are skipped, and Twist or Taper do not
/// darken the soft shadows far from the part (see generateSceneCode)
std::string
exportShadertoy(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds = nullptr);

#endif  // SHADERTOYEXPORT_H
