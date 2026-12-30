#ifndef SCENEVIEWS_H
#define SCENEVIEWS_H

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/bounds.h"
#include "core/cameraguides.h"
#include "core/nodelibrary.h"
#include "core/printcheck.h"
#include "core/scene.h"
#include "gpu/distancebake.h"
#include "gpu/rendercost.h"
#include "gpu/viewportrenderer.h"

/// \brief a fixed direction to look at the scene from. Z is up; the front view looks along +Y.
enum class SceneView
{
   Front,         //!< orthographic, from -Y
   Side,          //!< orthographic, from +X
   Top,           //!< orthographic, from +Z, +Y up in the image
   ThreeQuarter,  //!< perspective, from the front right and above
};

/// \brief returns the view for a name (front, side, top, three_quarter), if there is one.
std::optional<SceneView> sceneViewFromName(std::string_view name);

/// \brief returns the name of a view as used on the command line and in file names.
const char* sceneViewName(SceneView view);

/// \brief what drawing a view cost (SceneRenderOptions::cost). Each array is by kind: the view ray, shadows, normals and
/// occlusion, and glass.
struct ViewCost
{
   std::array<float, 4> evaluations{};  //!< average scene evaluations per model pixel
   std::array<float, 4> parts{};        //!< average parts computed per model pixel
   std::filesystem::path parts_path;    //!< the image coloured by parts computed
   std::vector<PartCost> per_part;      //!< by time, most expensive first; parts never computed are left out
   std::vector<PartCost> per_top_part;  //!< the same summed by the scene's top-level objects, most expensive first
};

/// \brief what drawing one view produced.
struct RenderedView
{
   SceneView view = SceneView::Front;
   std::string name;  //!< the view's name, or turntable_<frame>
   std::filesystem::path path;
   std::filesystem::path guides_path;  //!< the copy with the camera guides, empty without them
   float coverage = 0.0f;              //!< share of the image the model covers, 0..1; 0 means the view shows nothing
   float seconds = 0.0f;               //!< drawing it, framing and every smoothing sample included
   std::optional<ViewCost> cost;
};

/// \brief what drawing a scene produced.
struct SceneRenderResult
{
   std::vector<RenderedView> views;
   std::optional<Bounds> bounds;  //!< the measured box around the visible objects, if it could be measured
   std::vector<std::string> generator_messages;
   std::optional<DistanceBake::Statistics> bake;  //!< the stored distance field the views were drawn with, if any
};

/// \brief how to draw the views.
struct SceneRenderOptions
{
   std::vector<SceneView> views;
   int size = 512;  //!< the longer side of each image in pixels; the other follows the model's shape in that view
   bool show_grid = false;
   /// colour each pixel by how often the scene was evaluated for it, write a second image coloured by parts computed,
   /// and report the averages and the cost per part
   bool cost = false;
   /// draw the surface checker instead of the shaded scene: how patterns lie on the shapes' surface coordinates
   bool surface_check = false;
   std::optional<float> surface_check_mm;  //!< the checker's square; empty: one that suits the model
   /// compute the scene at every step of every ray instead of reading its stored distance field far from surfaces
   bool exact = false;
   float time = 0.0f;    //!< the scene's animation time, seconds
   int film_frames = 0;  //!< above 0: a film of this many high quality pictures from time on, through the scene's camera
   float film_fps = 30.0f;
   PathTraceSettings path_trace{.passes = 0};  //!< passes above 0 draw the views as high quality pictures
   std::string matcap;                         //!< a built-in MatCap colours every surface instead of lights and materials; empty for none
   bool matcap_tint = false;                   //!< tint the MatCap with each surface's material colour
   bool print_check = false;                   //!< colour overhangs red and thin walls blue (shaders/printcheck.glsl)
   printcheck::Limits print_limits;
   /// draw this many frames of one turn around the model (from the three-quarter view's height, one camera for all,
   /// so the model keeps its size) instead of the views; 0 for none
   int turntable_frames = 0;
   float yaw_degrees = 0.0f;            //!< turns the three-quarter view and the turntable's start about the vertical axis
   std::optional<float> pitch_degrees;  //!< the three-quarter view's height above the horizon; empty for the default
   /// frame this box instead of the measured model, without fitting the camera to the picture: the camera then stays the
   /// same whatever the scene shows, for clips of an animation (one --time per frame)
   std::optional<Bounds> frame;
   std::optional<ShotCamera> camera;  //!< takes 16:9 pictures from here, whatever the view
   /// lines drawn on a copy of each view, <prefix>_<view>_guides.png; not for films and turntables
   CameraGuides guides;
   int size_reference_object = 0;  //!< the size reference stands beside this object; 0 for where the camera looks
   std::filesystem::path folder;
   std::string file_prefix;  //!< files are named <prefix>_<view>.png, turntable frames <prefix>_turntable_<frame>.png
};

/// \brief draws the scene with the viewport's renderer and its generated code, one PNG per view, each framed to the
/// scene's measured bounds. Needs a current OpenGL 4.5 context.
bool renderSceneViews(
   const Scene& scene,
   const NodeLibrary& library,
   const SceneRenderOptions& options,
   SceneRenderResult& result,
   std::string& error
);

#endif  // SCENEVIEWS_H
