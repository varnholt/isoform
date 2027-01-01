#ifndef SETTINGS_H
#define SETTINGS_H

#include <filesystem>
#include <string>
#include <vector>

#include "core/cameraguides.h"
#include "core/filepaths.h"
#include "core/units.h"
#include "editor/appearance.h"

/// \brief how many parts the Parts panel lists under Recent.
constexpr std::size_t max_recent_parts = 12;

/// \brief range of the Parts panel's picture size, in unscaled pixels.
constexpr float smallest_part_picture = 56.0f;
constexpr float largest_part_picture = 256.0f;
constexpr float smallest_tile = 40.0f;
constexpr float largest_tile = 160.0f;

/// \brief the user's editor preferences, kept in settings.json next to the program; the browser page keeps them in
/// its local storage.
struct Settings
{
   DisplayUnit display_unit = DisplayUnit::Millimetre;
   bool snap_enabled = false;  //!< gizmo snapping; Ctrl while dragging inverts it
   float grid_snap_mm = 1.0f;  //!< move snap step
   float angle_snap_degrees = 15.0f;
   bool surface_snap = false;  //!< creating and placing turn shapes to the surface under the cursor (3ds Max AutoGrid)
   bool gizmo_local = false;   //!< gizmo axes follow the object instead of the world
   int view_count = 1;
   bool left_collapsed = false;
   bool right_collapsed = false;
   bool show_timeline = false;  //!< the strip under the viewport: Timeline and plugins
   bool show_grid = true;
   bool show_camera_guides = false;  //!< composition lines and a size reference over the view
   CameraGuides camera_guides{.golden_ratio = true};
   PictureCorner placement_corner = PictureCorner::LowerLeft;  //!< where "Place on golden ratio" puts the object
   HorizonLine placement_horizon = HorizonLine::Upper;
   bool draft_shading = false;            //!< the viewport always uses its quick shading
   bool matcap_display = false;           //!< the viewport colours surfaces from a MatCap instead of lights and materials
   std::string matcap = "clay_red";       //!< the built-in MatCap the MatCap display uses (see core/matcaps.h)
   bool matcap_tint = false;              //!< the MatCap display tints the MatCap with each surface's material colour
   bool cost_display = false;             //!< the viewport shows the render cost heat map instead of the shaded scene
   bool surface_check_display = false;    //!< the viewport shows the surface checker instead of the shaded scene
   float surface_check_mm = 0.0f;         //!< the surface checker's square; 0 picks one that suits the model
   bool print_checks = false;             //!< the viewport colours overhangs and thin walls (shaders/printcheck.glsl)
   float print_min_wall_mm = 0.8f;        //!< print checks: walls thinner than this are coloured
   float print_overhang_degrees = 45.0f;  //!< print checks: surfaces facing down more steeply (from the vertical) are coloured
   bool draft_while_dragging = true;      //!< the viewport uses its quick shading while the view, a gizmo or a value is dragged
   float grid_spacing_mm = 10.0f;
   Appearance appearance;                            //!< colour theme, sizes, accent colour and icons (View > Appearance)
   std::vector<std::filesystem::path> recent_files;  //!< newest first
   std::vector<std::string> favourite_parts;         //!< ids of Library parts, in the order they were starred
   std::vector<std::string> recent_parts;            //!< ids of Library parts, last used first
   float tile_size = 60.0f;                          //!< least width of a Create or Materials tile, in unscaled pixels
   float part_picture_size = 92.0f;                  //!< least width of a Library picture, in unscaled pixels
   int window_width = 1600;
   int window_height = 960;
   bool window_maximized = false;

   /// \brief puts a file at the top of the recent list.
   void addRecentFile(const std::filesystem::path& path);

   /// \brief reads the settings; missing or broken files leave the defaults.
   void load(const std::filesystem::path& path);

   /// \brief writes the settings; failures are ignored because they only cost the preferences.
   void save(const std::filesystem::path& path) const;
};

/// \brief returns the folder that holds the settings, the window layout and the user's own nodes: programFolder(),
/// except on macOS, where it is ~/Library/Application Support/Isoform (made when missing): an app bundle must not
/// change, and Finder starts apps in /.
std::filesystem::path settingsFolder();

#endif  // SETTINGS_H
