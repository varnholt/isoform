#ifndef VIEWPORTPANEL_H
#define VIEWPORTPANEL_H

#include <array>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/editorcontext.h"
#include "editor/navigationresolution.h"
#include "editor/orbitcamera.h"
#include "editor/referenceimages.h"
#include "gpu/rendercost.h"
#include "gpu/scenebounds.h"
#include "gpu/viewportrenderer.h"

/// \brief one frame of mouse input played back instead of the real mouse, for checks without a person at the screen.
struct ScriptedMouse
{
   glm::vec2 position{0.5f};  //!< as fractions of the viewport size, origin top left
   bool down = false;         //!< left button held
};

/// \brief the 3D view: draws the scene, and handles navigation, picking, the gizmo and the view cube.
///
/// Navigation follows 3ds Max: Alt+middle drag orbits, middle drag pans, the wheel zooms toward the
/// cursor and Alt+right drag zooms. Without a middle button (a touchpad), the pan handle under the view
/// cube, Shift+left drag and scrolling sideways or with Shift pan.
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

   /// \brief frames the whole scene, keeping the view direction.
   void zoomExtents(EditorContext& context);

   /// \brief frames the selection, keeping the view direction; everything when nothing is selected.
   void zoomSelected(EditorContext& context);

   /// \brief frames the model of the scene opened next, without its lights, once its objects are measured.
   void frameModelOfNextScene();

   /// \brief looks through the camera stored in the scene, when it has one, instead of framing the model of a new scene.
   void useStoredCamera();

   /// \brief uses the measured object boxes for faster rendering and for framing; may be nullptr.
   void setBounds(const SceneBounds* bounds);

   /// \brief plays these mouse steps to the active viewport tool, one per frame.
   void setScriptedMouse(std::vector<ScriptedMouse> steps);

   /// \brief switches to a named view.
   void setView(ViewPreset preset);

   /// \brief returns the camera, e.g. to start the Shadertoy export from the same view.
   const OrbitCamera& camera() const;

   /// \brief returns true while the user drags the view or the gizmo.
   bool isInteracting() const;

   /// \brief returns true while the scene shader builds in the background, so frames keep coming for the overlay.
   bool isBuildingShader() const;
   /// \brief returns true on the first start on this computer until the first model shows: every shader is built
   /// from its source then, which takes much longer than later starts
   bool isFirstStart() const;

   /// \brief returns true while a still view is being smoothed, so frames keep coming until it is done.
   bool isRefining() const;

private:
   enum class Drag
   {
      None,
      Orbit,
      Pan,
      Zoom,
      Click,
   };

   /// \brief whether framing the whole scene also fits the lights; lights far from the model would shrink it to a dot.
   enum class Framing
   {
      Model,
      ModelAndLights,
   };

   /// \brief a framing that waits for the measured boxes instead of measuring itself.
   struct PendingZoom
   {
      int id = 0;
      Framing framing = Framing::Model;
   };

   void updateScene(EditorContext& context, bool gizmo_changed = false);
   /// \brief returns the scene code with the render cost heat map's counters while the heat map shows.
   GeneratedScene withCostCounters(GeneratedScene scene) const;

   /// \brief the surface checker's square: the user's choice, or one that suits the scene.
   float surfaceCheckSquare(const EditorContext& context) const;
   void drawContents(EditorContext& context);
   void handleMouse(EditorContext& context, const glm::vec2& origin, const glm::vec2& size, bool gizmo_hovered);
   bool drawGizmo(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
   void frameBounds(const Bounds& bounds);
   void frameObject(EditorContext& context, int id, Framing framing);
   void keepModelInReach();
   void updateBakedDistances(EditorContext& context, bool dragging);
   bool modelOutOfView() const;
   void drawBringBack(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
   void acceptDrop(EditorContext& context);
   std::pair<glm::vec3, glm::vec3> rayAt(const glm::vec2& mouse) const;
   void runTool(EditorContext& context, const ViewportToolExtension& tool, const glm::vec2& origin, const glm::vec2& size, bool hovered);
   glm::vec3 selectionCenter(const EditorContext& context) const;
   bool _maximized = false;  //!< the viewport fills the window, as drawn last
   void drawOverlay(EditorContext& context, const glm::vec2& origin, const glm::vec2& size);
   glm::vec3 orbitPivot(const EditorContext& context) const;
   glm::ivec2 toPixels(const glm::vec2& point) const;

   ViewportRenderer _renderer;
   NavigationResolution _navigation_resolution;
   GeneratedScene _bake_scene;  //!< the scene last asked for, to store its distances once it stops changing
   KeptCode _kept_code;         //!< functions the next scene code keeps, so removing parts needs no new program (#9)
   bool _keep_code = true;      //!< false after code with kept functions failed to build, until another scene is opened
   bool _bake_wanted = false;
   double _bake_after = 0.0;  //!< ImGui time from which the store may be made
   ReferenceImages _references;
   std::array<OrbitCamera, 4> _cameras;
   int _active = 0;
   bool _visible = true;  //!< false behind another tab, where nothing is drawn and so nothing finishes
   int _view = 0;
   bool _frame_all = false;
   bool _scene_shows_cost = false;           //!< the scene code in use counts its work for the render cost heat map
   bool _scene_shows_surface_check = false;  //!< the scene code in use was built for the surface checker
   std::vector<PartCost> _part_costs;        //!< the parts that took the most time in the last counted frame
   double _next_cost_sample = 0.0;           //!< ImGui time from which the work per part is counted again
   int _scene_revision = -1;
   int _scene_generation = -1;
   std::string _scene_error;
   std::string _shading_warning;   //!< set while the program in use shades pixels wrongly (see pollShadingFailures)
   std::string _generator_errors;  //!< problems of the requested scene code, shown once it is in use
   std::optional<PendingZoom> _zoom_pending;
   bool _frame_model_of_next_scene = false;
   bool _use_stored_camera = false;
   Drag _drag = Drag::None;
   int _drag_button = 0;  //!< the ImGuiMouseButton that holds the drag
   glm::vec3 _orbit_pivot{0.0f};
   glm::vec2 _drag_start{0.0f};
   glm::vec2 _origin{0.0f};
   glm::vec2 _size{1.0f};
   float _pixel_scale = 1.0f;
   int _hovered_id = -1;
   float _last_wheel_time = -1.0f;
   glm::mat4 _pivot{1.0f};  //!< gizmo matrix for a multiple selection, kept during a drag so changes do not compound
   const SceneBounds* _bounds = nullptr;
   std::optional<Bounds> _model_box;  //!< the last complete box around the scene, kept while objects are re-measured
   bool _waiting_for_bounds = false;
   bool _measuring_opened_scene = false;  //!< only the grid shows until the opened scene's objects are measured
   bool _requested_model = false;         //!< the scene code asked for last has parts to show
   bool _showing_model = false;           //!< the program in use shows parts, not only the grid
   bool _built_a_model = false;           //!< a program that shows parts was built since the editor started
   double _opened_at = 0.0;               //!< ImGui time when the scene being measured was opened
   std::vector<ScriptedMouse> _script;
   std::size_t _script_step = 0;
   bool _script_down = false;
   bool _cube_dragged = false;
   bool _swallow_click = false;  //!< the click that made a view active must not also act in it
};

#endif  // VIEWPORTPANEL_H
