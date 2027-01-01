#ifndef EDITORCONTEXT_H
#define EDITORCONTEXT_H

#include <IconsFontAwesome6.h>

#include <functional>
#include <glm/vec3.hpp>
#include <map>
#include <optional>
#include <string>

#include "core/nodelibrary.h"
#include "editor/commands.h"
#include "editor/document.h"
#include "editor/editorextensions.h"
#include "editor/logwindow.h"
#include "editor/profileplane.h"
#include "editor/settings.h"
#include "gpu/scenebounds.h"
#include "gpu/viewportrenderer.h"

class VolumeSampler;

/// \brief window titles of the docked panels; the dock layout places windows by these names.
namespace panel_names
{
constexpr const char* create = ICON_FA_SHAPES "  Create###create";
constexpr const char* library = ICON_FA_GEARS "  Parts###library";
constexpr const char* materials = ICON_FA_PALETTE "  Materials###materials";
constexpr const char* scene = ICON_FA_LIST "  Scene###scene";
constexpr const char* modify = ICON_FA_SLIDERS "  Properties###modify";
constexpr const char* camera_guides = ICON_FA_CAMERA "  Camera guides###camera_guides";
constexpr const char* viewport = ICON_FA_CUBE "  Viewport###viewport";
constexpr const char* creator = ICON_FA_WAND_MAGIC_SPARKLES "  Creator###creator";
}  // namespace panel_names

/// \brief the transform tool, as in 3ds Max: Q select, W move, E rotate, R scale.
enum class Tool
{
   Select,
   Move,
   Rotate,
   Scale,
};

/// \brief what surrounds the objects of a scene: rows of the Scene list whose settings the Properties panel shows.
enum class Surrounding
{
   Sky,
   Water,
   Picture,
};

/// \brief the pages of the Properties panel.
enum class PropertiesPage
{
   Shape,
   Modifiers,
   Material,
};

/// \brief a pattern or cutter that was clicked or dropped, while the user is asked where it goes.
struct PartChoice
{
   std::string type_id;
   std::map<std::string, float> values;  //!< e.g. the size searched for
   int target_id = 0;                    //!< the object it can go on
   bool opened = false;
};

class PartPictures;

/// \brief what every panel works with; owned by the editor.
struct EditorContext
{
   Document& document;
   const NodeLibrary& library;
   Settings& settings;
   CommandQueue& commands;
   LogWindow& log;
   Tool tool = Tool::Move;
   std::string hint;  //!< status bar text for what is under the mouse, cleared every frame
   std::function<glm::vec3()> focus_point;
   EditorExtensions* extensions = nullptr;  //!< what modules and plugins add: panels, menu items, viewport tools
   PartPictures* pictures = nullptr;        //!< shaded pictures of shapes and parts for their tiles
   std::string active_tool;                 //!< id of the viewport tool that owns the left mouse button, empty for none
   std::string create_type_id;              //!< primitive or profile the drag-creation tool places
   BooleanMode create_mode = BooleanMode::Union;
   BooleanMode chosen_mode = BooleanMode::Union;  //!< what new shapes do, as chosen in the Create panel; Alt and Ctrl override it per click
   std::map<std::string, float> create_values;    //!< parameter values the next created part gets, e.g. the size searched for
   std::optional<PartChoice> part_choice;
   bool show_retopology = false;
   bool show_creator = false;
   bool focus_creator = false;                     //!< opens the Creator and brings it to the front
   std::optional<NodeKind> creator_request;        //!< opens the Creator for a shape (Primitive) or a material
   std::string how_to_request;                     //!< id of the task the guide is asked to walk through, see howto
   std::optional<Surrounding> surrounding;         //!< picked in the Scene list; only while no object is selected
   std::optional<PropertiesPage> properties_page;  //!< asks the Properties panel to turn to this page
   WireOverlay wire;
   bool show_references = false;
   profileplane::Plane profile_plane = profileplane::Plane::XY;  //!< the plane new 2D profiles are drawn on
   const SceneBounds* scene_bounds = nullptr;                    //!< measured object boxes, for sizes and framing
   VolumeSampler* sampler = nullptr;                             //!< samples scene code on the GPU, e.g. to convert to a sculpt
   int outline_point = -1;          //!< the point picked in the selected outline's point list and in Edit points, -1 for none
   float drop_sink_mm = 0.0f;       //!< how deep Drop to ground presses objects into what they land on
   bool live_clock = true;          //!< what follows the clock shows this computer's time, not the time of the pictures
   int animated_revision = -1;      //!< the document revision the timeline's last shown time made; drawn like a gizmo drag
   bool animation_playing = false;  //!< the timeline plays, so the editor needs frames without input
   int surface_map_gizmo = -1;      //!< the primary object's Surface Map modifier whose gizmo the tools drag, -1 for none
   bool tool_busy = false;  //!< a viewport tool is in the middle of an edit, so it stays one undo step  //!< where new objects appear: the
                            //!< surface at the view centre or the camera target
};

#endif  // EDITORCONTEXT_H
