#ifndef ARGUMENTS_H
#define ARGUMENTS_H

#include "cli/animationcommands.h"
#include "cli/curvetubecommand.h"
#include "cli/repeatcommand.h"
#include "cli/shadowboxcommand.h"
#include "core/printcheck.h"
#include "gpu/retopologyrun.h"

#include <glm/vec2.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

constexpr int exit_problems = 1;
constexpr int exit_usage = 2;

/// \brief the usage text printed when the arguments do not fit a command.
extern const char* const usage_text;

/// \brief what isoform_cli decal puts on a part: an image laid out by its surface coordinates.
struct DecalRequest
{
   std::string image;         //!< PNG, JPEG or BMP file
   int surface_part = -1;     //!< the part of the surface it lies on (one side of a Box map, one limb); -1 for every part
   float width = 50.0f;       //!< mm
   glm::vec2 at{0.0f, 0.0f};  //!< mm across and up the surface from the part's middle
   float angle_degrees = 0.0f;
   float opacity = 1.0f;
};

/// \brief what isoform_cli surface-map sets on a part's Surface Map; values left out stay as they are.
struct SurfaceMapRequest
{
   std::string mode;                        //!< from_shape, planar, box, cylinder, sphere, along_curve, along_skeleton_limb, box_by_surface
   std::optional<glm::vec2> tile;           //!< repeats across the gizmo, or round and along each part
   std::optional<glm::vec2> offset;         //!< shares of one repeat
   std::optional<float> rotation_degrees;   //!< about the mapping's axis
   bool fit = false;                        //!< put the gizmo around the part's measured box again
   std::optional<int> fix_part;             //!< the part whose fix the next three change
   std::optional<bool> from_other_end;      //!< the fixed part's rows start at its other end
   std::optional<bool> reversed;            //!< the fixed part's rows go round the other way
   std::optional<float> seam_turn_degrees;  //!< how far the fixed part's seam is turned
   bool clear_fixes = false;                //!< drop all part fixes first
};

/// \brief what isoform_cli export-asset --auto-unwrap asks for.
struct AutoUnwrapRequest
{
   bool enabled = false;
   bool share_mirrored = false;
   int padding = 4;           //!< pixels kept free around each chart
   std::string layout_image;  //!< where to write the charts coloured by stretch; empty for nowhere
};

struct Arguments
{
   std::string command;
   std::string scene;
   std::vector<int> parts;
   std::string out;
   std::string views = "front,side,top,three_quarter";
   int size = 512;
   float resolution = 0.5f;
   bool grid = false;
   bool cost = false;
   bool surface_check = false;
   std::optional<float> surface_check_mm;  //!< the checker's square; empty: one that suits the model
   bool exact = false;
   int path_trace_passes = 0;      //!< 0: the viewport's quick shading
   std::optional<float> exposure;  //!< these replace what the scene file says about its pictures
   std::optional<float> vignette;
   std::optional<float> shutter;
   std::vector<float> haze;                 //!< red, green, blue and thickness per metre
   std::vector<float> lens;                 //!< radius and focus, mm
   std::vector<std::vector<float>> flares;  //!< place (mm), colour and strength of each
   std::vector<float> free_camera;          //!< eye, target (mm), horizontal angle of view and roll (degrees)
   int film_frames = 0;
   float film_fps = 30.0f;
   bool print_check = false;
   printcheck::Limits print_limits;
   std::string matcap;
   bool matcap_tint = false;
   bool json_output = false;
   bool resolution_given = false;
   int max_balls = max_skeleton_balls;
   RetopologyOptions retopology;
   int texture_size = 1024;                                        //!< export-asset: the texture size the UV charts are packed for
   AutoUnwrapRequest auto_unwrap;                                  //!< export-asset only
   std::vector<std::pair<std::string, std::string>> sculpt_steps;  //!< brush options and strokes, in the order given
   ShadowBoxRequest shadowbox;                                     //!< shadowbox only: the silhouettes and placement
   CurveTubeRequest curve_tube;                                    //!< curve-tube only
   RepeatRequest repeat;                                           //!< repeat-along only
   KeyRequest key;
   SurfaceMapRequest surface_map;  //!< surface-map only
   DecalRequest decal;             //!< decal only
   ShadertoyCamera camera;
   std::optional<float> time;           //!< render: the animation time to show
   int turntable_frames = 0;            //!< render: frames of one turn around the model instead of the views
   float yaw_degrees = 0.0f;            //!< render: turns the three-quarter view about the vertical axis
   std::optional<float> pitch_degrees;  //!< render: the three-quarter view's height above the horizon
   std::optional<Bounds> frame;         //!< render: the box to frame instead of the model
   std::string format;                  //!< export: stl or the id of a plugin export format
   std::string plugin_folder;           //!< export, plugins: where compiled plugins are; empty for next to the program
};

/// \brief reads the command and its options; nullopt when they do not fit together.
std::optional<Arguments> parseArguments(int argc, char** argv);

#endif  // ARGUMENTS_H
