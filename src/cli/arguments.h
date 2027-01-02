#ifndef ARGUMENTS_H
#define ARGUMENTS_H

#include "cli/animationcommands.h"
#include "cli/curvetubecommand.h"
#include "cli/partscommand.h"
#include "cli/placecommand.h"
#include "cli/repeatcommand.h"
#include "cli/shadowboxcommand.h"
#include "core/cameraguides.h"
#include "core/camerashot.h"
#include "core/geartrain.h"
#include "core/printcheck.h"
#include "core/wear.h"
#include "gpu/retopologyrun.h"

#include <array>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

constexpr int exit_problems = 1;
constexpr int exit_usage = 2;

/// \brief the usage text printed when the arguments do not fit a command.
extern const char* const usage_text;

/// \brief the decal command's names for the image projections, in the order of ImageMapping::projection.
inline constexpr std::array<const char*, 5> image_projection_names = {"triplanar", "front", "side", "top", "surface"};

/// \brief what isoform_cli decal puts on a part: an image laid out by its surface coordinates, or how it changes the
/// image of a layer it already has. Values left out take their defaults on a new layer and stay as they are on one
/// that is changed.
struct DecalRequest
{
   std::string image;                //!< PNG, JPEG or BMP file
   std::optional<int> layer;         //!< the material layer to change instead of adding one
   bool remove = false;              //!< with layer: take the image off (and the layer, unless it is the base)
   std::optional<int> projection;    //!< ImageMapping::projection; a new layer lies on the surface
   std::optional<bool> repeat;       //!< tile the image; a new layer does not
   std::optional<int> surface_part;  //!< the part of the surface it lies on (one side of a Box map, one limb); -1 for every part
   std::optional<float> width;       //!< mm
   std::optional<glm::vec2> at;      //!< mm across and up the surface from the part's middle
   std::optional<float> angle_degrees;
   std::optional<float> opacity;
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
   std::optional<glm::vec3> gizmo_position;  //!< mm, in the part's space
   std::optional<glm::vec3> gizmo_rotation;  //!< degrees, X then Y then Z
   std::optional<glm::vec3> gizmo_size;      //!< mm
   std::optional<float> bend_degrees;        //!< along_curve: how far the axis bends over the gizmo's height
   std::optional<glm::vec3> start_at;        //!< a point on the part: its surface part's rows start at the end nearest it
   std::optional<glm::vec3> seam_at;         //!< a point on the part: its surface part's seam is turned onto it
   std::vector<glm::vec3> probe;             //!< points on the part whose surface coordinates are listed
};

/// \brief what isoform_cli export-asset --auto-unwrap asks for.
struct AutoUnwrapRequest
{
   bool enabled = false;
   bool share_mirrored = false;
   int padding = 4;           //!< pixels kept free around each chart
   std::string layout_image;  //!< where to write the charts coloured by stretch; empty for nowhere
};

/// \brief what isoform_cli drive was given: the object of --part is turned by another one.
struct DriveRequest
{
   int by = 0;                          //!< the driver
   std::optional<float> clock_seconds;  //!< the time of day drives the part: seconds for one turn
   float ticks_per_second = 0.0f;       //!< with clock_seconds; 0 moves evenly
   DriveKind kind = DriveKind::Mesh;
   std::optional<float> angle_degrees;  //!< not given: from where the part stands
   std::optional<float> offset;         //!< mm along the axle; not given: from where the part stands
   bool flipped = false;
   std::optional<float> swing_degrees;  //!< with kind Swing
   bool free = false;
};

/// \brief changes to a scene's sky (isoform_cli sky and render); values not given stay as they are.
struct SkyRequest
{
   std::optional<bool> enabled;
   std::vector<float> sun;  //!< turn and height, degrees
   std::optional<float> brightness;
   std::optional<float> haze;
   std::optional<float> clouds;
   std::optional<float> cloud_variation;
   std::optional<float> cloud_direction;
   std::optional<float> cloud_stretch;
   std::optional<float> horizon_clouds;
   std::optional<float> blue;
   std::optional<float> horizon_blue;

   /// \brief returns where the value of a command line option goes, or nullptr when the option is not one of a single number.
   std::optional<float>* number(std::string_view option);

   /// \brief applies the request; any value given turns the sky on unless the request turns it off.
   void applyTo(Sky& sky) const;
};

/// \brief changes to a scene's water (isoform_cli water and render); values not given stay as they are.
struct WaterRequest
{
   std::optional<bool> enabled;
   std::optional<float> level;
   std::vector<float> waves;  //!< height, length and, when given, direction in degrees
   std::optional<glm::vec3> color;
   std::optional<float> clear_depth;
   std::optional<float> foam;
   std::optional<float> splash;
   std::vector<float> stretch;  //!< amount and, when given, direction in degrees
   std::vector<float> breaker;  //!< distance from the shore, height and, when given, gaps and number of lines
   std::optional<glm::vec3> deep_color;
   std::optional<float> deep_depth;

   /// \brief applies the request; any value given turns the water on unless the request turns it off.
   void applyTo(Water& water) const;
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
   bool path_traced_shadertoy = false;  //!< two tabs that follow light, instead of the quick shading
   int path_trace_passes = 0;           //!< 0: the viewport's quick shading
   std::optional<float> exposure;       //!< these replace what the scene file says about its pictures
   std::optional<float> vignette;
   std::optional<bool> denoise;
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
   std::vector<std::string> retopology_given;                      //!< the retopology options on the command line, in their order
   int texture_size = 1024;                                        //!< export-asset: the texture size the UV charts are packed for
   AutoUnwrapRequest auto_unwrap;                                  //!< export-asset only
   std::vector<std::pair<std::string, std::string>> sculpt_steps;  //!< brush options and strokes, in the order given
   ShadowBoxRequest shadowbox;                                     //!< shadowbox only: the silhouettes and placement
   CurveTubeRequest curve_tube;                                    //!< curve-tube only
   RepeatRequest repeat;                                           //!< repeat-along only
   PlaceRequest place;                                             //!< drop and scatter
   KeyRequest key;
   PartListRequest part_list;                          //!< parts only
   SavePartRequest save_part;                          //!< save-part only
   AddPartRequest add_part;                            //!< add-part only
   SurfaceMapRequest surface_map;                      //!< surface-map only
   DecalRequest decal;                                 //!< decal only
   CameraGuides guides;                                //!< render only: drawn on a copy of each picture
   PictureCorner crossing = PictureCorner::LowerLeft;  //!< place-camera: the golden ratio crossing the object goes to
   HorizonLine horizon = HorizonLine::Upper;           //!< place-camera: the line the horizon goes to
   DriveRequest drive;                                 //!< drive only
   std::string wear_kind;                              //!< wear: a kind of wear::kinds(), or "list"
   WearOptions wear;                                   //!< wear only
   SkyRequest sky;                                     //!< sky and render
   WaterRequest water;                                 //!< water and render
   ShadertoyCamera camera;
   std::optional<float> time_of_day;    //!< render: seconds since midnight, instead of the scene's
   std::optional<float> time;           //!< render: the animation time to show
   int turntable_frames = 0;            //!< render: frames of one turn around the model instead of the views
   float yaw_degrees = 0.0f;            //!< render: turns the three-quarter view about the vertical axis
   std::optional<float> pitch_degrees;  //!< render: the three-quarter view's height above the horizon
   std::optional<Bounds> frame;         //!< render: the box to frame instead of the model
   std::string format;                  //!< export: stl or the id of a plugin export format
   std::string plugin_folder;           //!< export, plugins: where compiled plugins are; empty for next to the program
   int undo_steps = 1;                  //!< undo: how many changes to take back
   bool undo_list = false;              //!< undo: only list the earlier versions
};

/// \brief returns the camera that the eight numbers of --camera describe.
ShotCamera shotCameraFrom(const std::vector<float>& numbers);

/// \brief reads the command and its options; nullopt when they do not fit together.
std::optional<Arguments> parseArguments(int argc, char** argv);

#endif  // ARGUMENTS_H
