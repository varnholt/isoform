#ifndef ORBITCAMERA_H
#define ORBITCAMERA_H

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "core/bounds.h"
#include "core/camerashot.h"
#include "gpu/viewportrenderer.h"

/// \brief the named views of the viewport, as in 3ds Max.
enum class ViewPreset
{
   Perspective,
   User,  //!< an axis view that was orbited: still orthographic, no longer aligned
   Top,
   Bottom,
   Front,
   Left,
};

/// \brief a camera that looks at a target point from a direction and distance. Z is up, lengths are millimetres.
///
/// Yaw turns around Z (0 looks from +X), pitch raises the eye above the XY plane.
struct OrbitCamera
{
   /// \brief returns the matrices and eye position for a viewport of the given aspect ratio.
   ViewportCamera viewportCamera(float aspect) const;

   /// \brief returns the eye position.
   glm::vec3 eye() const;

   /// \brief returns the unit vectors pointing right, up and away from the eye into the scene.
   glm::vec3 right() const;
   glm::vec3 up() const;
   glm::vec3 forward() const;

   /// \brief returns how many millimetres one pixel covers at the target's depth.
   float millimetresPerPixel(float viewport_height) const;

   /// \brief turns the view around a pivot by yaw and pitch changes in degrees.
   void orbit(const glm::vec3& pivot, float yaw_delta, float pitch_delta);

   /// \brief shifts the view sideways by a pixel offset.
   void pan(const glm::vec2& pixels, float viewport_height);

   /// \brief moves closer (factor below 1) or away, keeping the point under the cursor in place.
   /// \param cursor offset of the cursor from the viewport centre in pixels, y down
   void zoom(float factor, const glm::vec2& cursor, float viewport_height);

   /// \brief switches to a named view, keeping the target and distance.
   void setPreset(ViewPreset view);

   /// \brief returns true for the axis views and orbited axis views.
   bool isOrthographic() const;

   /// \brief returns the camera that takes the picture shown by the largest 16:9 frame in a viewport of this aspect ratio.
   ShotCamera shotCamera(float viewport_aspect) const;

   /// \brief looks through a picture's camera: the largest 16:9 frame in the viewport shows its picture, without its roll.
   /// \param subject the view turns around the point of the line of sight nearest to this
   void lookThrough(const ShotCamera& shot, float viewport_aspect, const glm::vec3& subject);

   /// \brief frames a sphere so it fills the view.
   void frame(const glm::vec3& center, float radius);

   /// \brief keeps the model within reach: the target stays near the box and the distance below a multiple of its
   /// size, and a broken camera (not a number) frames the box again. Also sets scene_reach_mm.
   void keepNear(const Bounds& box);

   glm::vec3 target{0.0f};
   float distance = 160.0f;
   float yaw_degrees = -60.0f;
   float pitch_degrees = 28.0f;
   float fov_degrees = 40.0f;
   ViewPreset preset = ViewPreset::Perspective;
   float scene_reach_mm = 0.0f;  //!< how far the model reaches from the target, 0 when unknown; orthographic views
                                 //!< put the eye just beyond it, so rays do not start far out in empty space
};

/// \brief returns the name shown in the viewport corner.
const char* presetName(ViewPreset preset);

#endif  // ORBITCAMERA_H
