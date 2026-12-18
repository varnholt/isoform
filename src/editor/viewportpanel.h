#ifndef VIEWPORTPANEL_H
#define VIEWPORTPANEL_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <string>

#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"
#include "gpu/viewportrenderer.h"
#include "gpu/volumesampler.h"

/// \brief the 3D view: draws the scene, and handles navigation, picking, the gizmo and the view cube.
///
/// Navigation follows 3ds Max: Alt+middle drag orbits, middle drag pans, the wheel zooms toward the
/// cursor and Alt+right drag zooms.
class ViewportPanel
{
public:
   /// \brief creates the renderer; needs the OpenGL context.
   bool initialize(std::string& error);

   /// \brief draws the panel as a docked window, or covering the whole work area when maximized.
   void draw(EditorContext& context, bool maximized);

   /// \brief handles the cursor keys and Page Up/Down for nudging, rotating and scaling the selection.
   void handleNudgeKeys(EditorContext& context);

   /// \brief returns the surface point at the centre of the view, or the camera target when nothing is there.
   glm::vec3 focusPoint() const;

   /// \brief frames the selection, or everything when nothing is selected.
   void zoomExtents(EditorContext& context, VolumeSampler& sampler);

   /// \brief switches to a named view.
   void setView(ViewPreset preset);

   /// \brief returns the camera, e.g. to start the Shadertoy export from the same view.
   const OrbitCamera& camera() const;

   /// \brief returns true while the user drags the view or the gizmo.
   bool isInteracting() const;

   /// \brief returns the shader compile problems of the last scene update, empty when it is fine.
   const std::string& sceneError() const;

private:
   enum class Drag
   {
      None,
      Orbit,
      Pan,
      Zoom,
      Click,
   };

   void updateScene(EditorContext& context);
   void drawContents(EditorContext& context);
   void handleMouse(EditorContext& context, const glm::vec2& origin, const glm::vec2& size, bool gizmo_hovered);
   bool drawGizmo(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
   void drawViewCube(const glm::vec2& origin, const glm::vec2& size);
   void drawOverlay(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
   glm::vec3 orbitPivot(const EditorContext& context) const;
   glm::ivec2 toPixels(const glm::vec2& point) const;

   ViewportRenderer _renderer;
   OrbitCamera _camera;
   int _scene_revision = -1;
   std::string _scene_error;
   Drag _drag = Drag::None;
   glm::vec3 _orbit_pivot{0.0f};
   glm::vec2 _drag_start{0.0f};
   glm::vec2 _origin{0.0f};
   glm::vec2 _size{1.0f};
   float _pixel_scale = 1.0f;
   int _hovered_id = -1;
   float _last_wheel_time = -1.0f;
   bool _gizmo_was_used = false;
};

#endif  // VIEWPORTPANEL_H
