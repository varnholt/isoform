#ifndef SCENEVIEWS_H
#define SCENEVIEWS_H

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/bounds.h"
#include "core/nodelibrary.h"
#include "core/scene.h"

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

/// \brief what drawing one view produced.
struct RenderedView
{
   SceneView view = SceneView::Front;
   std::filesystem::path path;
   float coverage = 0.0f;  //!< share of the image the model covers, 0..1; 0 means the view shows nothing
};

/// \brief what drawing a scene produced.
struct SceneRenderResult
{
   std::vector<RenderedView> views;
   std::optional<Bounds> bounds;  //!< the measured box around the visible objects, if it could be measured
   std::vector<std::string> generator_messages;
};

/// \brief how to draw the views.
struct SceneRenderOptions
{
   std::vector<SceneView> views;
   int size = 512;  //!< the longer side of each image in pixels; the other follows the model's shape in that view
   bool show_grid = false;
   std::filesystem::path folder;
   std::string file_prefix;  //!< files are named <prefix>_<view>.png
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
