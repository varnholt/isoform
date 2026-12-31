#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "gpu/frametimings.h"

#include "editor/commands.h"
#include "editor/editorcontext.h"
#include "editor/viewportpanel.h"

/// \brief a developer aid that checks the look of the editor without a person at the screen.
///
///   ISOFORM_SNAPSHOT=<file.bmp>        saves the window after a few frames and quits
///   ISOFORM_FORCE_SHADER_WORKER=1      exercises shared-context compilation without native parallel compile
///   ISOFORM_SNAPSHOT_COMMANDS=<names>  comma-separated commands run first: stl, shadertoy, shortcuts,
///                                      top, front, left, perspective, zoom, rotate, scale, maximize,
///                                      draft, matcap, cost, checker, print_checks, guides, creator,
///                                      find, about, first_steps, timeline, sky, water
///   ISOFORM_SNAPSHOT_SCENE=<file>      opens this scene first
///   ISOFORM_SNAPSHOT_FRAMES=<count>    frames to draw before saving, e.g. more for a big scene's shader build
///   ISOFORM_SNAPSHOT_CAMERA=1          looks through the camera stored in that scene
///   ISOFORM_SNAPSHOT_SELECT=<id>       selects an object first
///   ISOFORM_SNAPSHOT_TOOL=<tool>[:<node>] starts a viewport tool, e.g. create:box or measure
///   ISOFORM_SNAPSHOT_MOUSE=<x,y,down;...> mouse steps for that tool, one per frame; x and y are fractions of
///                                      the viewport, down is 1 while the left button is held
///   ISOFORM_SNAPSHOT_PANEL=<panel>[:<scroll>] brings a panel to the front (create, library, materials, scene, modify,
///                                      modifiers, material)
///                                      and scrolls it, 0 at the top and 1 at the bottom
///   ISOFORM_SNAPSHOT_INPUT=<f,x,y,b;...> raw mouse from frame f on: x, y in window pixels, buttons left=1,
///                                      middle=4, 8 holds Alt (Alt+middle orbits), 16 holds Ctrl; an optional fifth
///                                      number turns the wheel once in frame f
///   ISOFORM_SNAPSHOT_TEXT=<f>:<text>   types this text in frame f, into the field clicked before; one per line
///   ISOFORM_SNAPSHOT_FRAME_TIMES=<file> writes how long each frame took, in ms, one per line; the first one
///                                      includes opening the scene. The .stages.csv sidecar records CPU time in ms
///                                      for native builds, draws, bounds, swaps and picks per frame.
///                                      A swap starts the next frame interval.
class Snapshot
{
public:
   /// \brief reads the environment.
   Snapshot();

   /// \brief returns true when a snapshot was asked for.
   bool isActive() const;

   /// \brief returns the commands to run once the editor is up.
   const std::vector<Command>& commands() const;

   /// \brief returns the scene file to open, empty for none.
   const std::filesystem::path& scene() const;

   /// \brief returns the object id to select, or -1.
   int selection() const;

   /// \brief returns true when the scene is to be seen through its stored camera.
   bool usesStoredCamera() const;

   /// \brief returns the viewport tool to start, empty for none.
   const std::string& tool() const;

   /// \brief returns the node the drag-creation tool places.
   const std::string& toolNode() const;

   /// \brief returns the mouse steps played to the tool.
   const std::vector<ScriptedMouse>& mouseSteps() const;

   /// \brief true when ISOFORM_SNAPSHOT_COMMANDS asks for "retopology": generate the selection's mesh in its panel.
   bool generatesRetopology() const;

   /// \brief brings the asked-for panel to the front and scrolls it; call between ImGui::NewFrame and the panels.
   void showPanel() const;

   /// \brief returns the page of the Properties panel to show.
   PropertiesPage propertiesPage() const;

   /// \brief starts timing frames, just before the scene is opened.
   void startTiming();

   /// Collect a blocking GPU wait only in synchronized snapshot traces.
   void waitForGpu(FrameStage stage) const;

   // ISOFORM_SNAPSHOT_INPUT entries are frame,x,y,buttons separated by semicolons (left=1, middle=4, 8 holds Alt, 16 holds Ctrl).
   void replayInput() const;

   /// \brief counts a finished frame; saves the picture when it is time: after the asked-for number of frames, and
   /// once the editor has settled (shader built, model measured, picture smoothed), so the camera and image are final.
   /// \param editor_busy true while the editor still works on the picture
   /// \return true when the program should quit
   bool frameDone(int framebuffer_width, int framebuffer_height, bool editor_busy);

private:
   std::filesystem::path _path;
   std::vector<Command> _commands;
   bool _retopology = false;
   int _selection = -1;
   bool _use_stored_camera = false;
   std::string _tool;
   std::string _tool_node;
   std::vector<ScriptedMouse> _mouse_steps;
   std::filesystem::path _scene;
   struct Input
   {
      int frame;
      float x;
      float y;
      int buttons;
      float wheel;
   };
   std::vector<Input> _input;
   std::map<int, std::string> _typed;  //!< by frame
   int _frames = 0;
   std::filesystem::path _frame_times_path;
   std::vector<float> _frame_times_ms;
   std::vector<FrameTimings> _stages;
   bool _capture_busy = false;  //!< ISOFORM_SNAPSHOT_BUSY=1: capture at the frame count, settled or not
   bool _synchronize = false;

   std::chrono::steady_clock::time_point _frame_start;
   std::chrono::steady_clock::time_point _started;
   int _frames_before_capture = 0;
   std::string _panel;
   PropertiesPage _page = PropertiesPage::Shape;
   float _panel_scroll = 0.0f;
};

#endif  // SNAPSHOT_H
