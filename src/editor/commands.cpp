#include "editor/commands.h"

#include <IconsFontAwesome6.h>

#include <algorithm>
#include <utility>

const std::vector<CommandInfo>& allCommands()
{
   static const std::vector<CommandInfo> commands{
      {Command::NewScene, "New", ICON_FA_FILE, "Ctrl+N", "File", ""},
      {Command::OpenScene, "Open...", ICON_FA_FOLDER_OPEN, "Ctrl+O", "File", ""},
      {Command::SaveScene, "Save", ICON_FA_FLOPPY_DISK, "Ctrl+S", "File", ""},
      {Command::SaveSceneAs, "Save as...", ICON_FA_FILE_PEN, "Ctrl+Shift+S", "File", ""},
      {Command::Quit, "Exit", ICON_FA_RIGHT_FROM_BRACKET, "Alt+F4", "File", ""},
      {Command::Undo, "Undo", ICON_FA_ARROW_ROTATE_LEFT, "Ctrl+Z", "Edit", "back revert"},
      {Command::Redo, "Redo", ICON_FA_ARROW_ROTATE_RIGHT, "Ctrl+Y", "Edit", ""},
      {Command::Group, "Group", ICON_FA_OBJECT_GROUP, "Ctrl+G", "Edit", "combine parent collection"},
      {Command::Ungroup, "Ungroup", ICON_FA_OBJECT_UNGROUP, "Ctrl+Shift+G", "Edit", ""},
      {Command::Duplicate, "Duplicate", ICON_FA_CLONE, "Ctrl+D", "Edit", "copy clone"},
      {Command::SaveAsPart, "Save as part...", ICON_FA_GEARS, "", "Edit", "my parts own library keep reuse preset asset"},
      {Command::Delete, "Delete", ICON_FA_TRASH_CAN, "Del", "Edit", "remove erase"},
      {Command::SelectAll, "Select all", ICON_FA_CHECK_DOUBLE, "Ctrl+A", "Edit", ""},
      {Command::InvertSelection, "Invert selection", ICON_FA_RIGHT_LEFT, "Ctrl+I", "Edit", ""},
      {Command::SelectNone, "Select none", ICON_FA_BAN, "Esc", "Edit", ""},
      {Command::ToolSelect, "Select", ICON_FA_ARROW_POINTER, "Q", "Tools", ""},
      {Command::ToolMove, "Move", ICON_FA_UP_DOWN_LEFT_RIGHT, "W", "Tools", "translate grab position"},
      {Command::ToolRotate, "Rotate", ICON_FA_ROTATE, "E", "Tools", "turn spin"},
      {Command::ToolScale, "Scale", ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER, "R", "Tools", "size resize"},
      {Command::ToggleGizmoSpace, "Local / world axes", ICON_FA_GLOBE, "X", "Tools", "gizmo coordinate system orientation"},
      {Command::ToggleSnap, "Snap", ICON_FA_MAGNET, "S", "Tools", "grid magnet"},
      {Command::ViewPerspective, "Perspective", ICON_FA_CUBE, "P", "View", "camera 3d"},
      {Command::ViewTop, "Top", ICON_FA_SQUARE_CARET_UP, "T", "View", ""},
      {Command::ViewBottom, "Bottom", ICON_FA_SQUARE_CARET_DOWN, "B", "View", ""},
      {Command::ViewFront, "Front", ICON_FA_SQUARE_FULL, "F", "View", ""},
      {Command::ViewLeft, "Left", ICON_FA_SQUARE_CARET_LEFT, "L", "View", ""},
      {Command::ZoomExtents, "Frame all", ICON_FA_EXPAND, "Z", "View", "zoom extents focus home fit"},
      {Command::ZoomSelected, "Frame selected", ICON_FA_CROSSHAIRS, "Shift+Z", "View", "zoom extents focus fit"},
      {Command::MaximizeViewport, "Maximize viewport", ICON_FA_MAXIMIZE, "Alt+W", "View", "full screen"},
      {Command::ToggleGrid, "Grid", ICON_FA_TABLE_CELLS, "G", "View > Display", ""},
      {Command::ToggleCameraGuides, "Camera guides", ICON_FA_CAMERA, "", "View > Display", "golden ratio thirds composition"},
      {Command::AddSky, "Sky and sun", ICON_FA_CLOUD_SUN, "", "Create", "environment outdoor daylight world hdri"},
      {Command::AddWater, "Water", ICON_FA_WATER, "", "Create", "sea lake ocean"},
      {Command::ToggleDraftShading, "Draft shading", ICON_FA_FEATHER, "D", "View > Display", "fast quick preview"},
      {Command::ToggleDraftWhileDragging, "Draft while dragging", ICON_FA_FEATHER_POINTED, "", "View > Display", ""},
      {Command::ToggleMatcap, "MatCap shading", ICON_FA_CIRCLE_HALF_STROKE, "Shift+M", "View > Display", "clay"},
      {Command::ToggleCostView, "Render cost heat map", ICON_FA_FIRE, "", "View > Display", "slow performance speed"},
      {Command::ToggleSurfaceCheck, "Surface checker", ICON_FA_CHESS_BOARD, "", "View > Display", "uv texture stretch"},
      {Command::TogglePrintChecks, "Print checks", ICON_FA_TRIANGLE_EXCLAMATION, "", "View > Display", "overhang thin wall 3d"},
      {Command::ExportShadertoy, "Shadertoy...", ICON_FA_CODE, "Ctrl+E", "Export", "shader glsl code"},
      {Command::ExportStl, "STL for 3D printing...", ICON_FA_PRINT, "Ctrl+Shift+E", "Export", "print slicer mesh"},
      {Command::PrintLayout, "Prepare print plates...", ICON_FA_BOXES_STACKED, "", "Export", "3d print bed"},
      {Command::ShowCreator, "Creator: your own shapes and materials...", ICON_FA_WAND_MAGIC_SPARKLES, "", "Create", "custom node glsl"},
      {Command::ShowRetopology, "Retopology...", ICON_FA_VECTOR_SQUARE, "", "Tools", "remesh quads mesh topology"},
      {Command::ToggleReferences, "Image references", ICON_FA_IMAGE, "", "View", "photo picture blueprint background trace"},
      {Command::ToggleTimeline, "Timeline", ICON_FA_CLOCK, "", "View", "animate animation keys keyframes play plugins"},
      {Command::ShowFinder, "Find...", ICON_FA_MAGNIFYING_GLASS, "Ctrl+F", "Help", "search command where"},
      {Command::ShowLog, "Log", ICON_FA_LIST, "", "View", "messages errors"},
      {Command::ShowShortcuts, "Keyboard shortcuts", ICON_FA_KEYBOARD, "F1", "Help", "keys hotkeys help mouse"},
      {Command::ShowHowTo, "Show me how...", ICON_FA_SIGNS_POST, "", "Help", "tutorial guide learn beginner help first steps start tour"},
      {Command::ShowAbout, "About Isoform", ICON_FA_CIRCLE_INFO, "", "Help", "version licence credits"},
      {Command::ResetLayout, "Reset layout", ICON_FA_WINDOW_RESTORE, "", "View", "panels windows lost missing"},
   };
   return commands;
}

const CommandInfo& commandInfo(Command command)
{
   const auto& commands = allCommands();
   return *std::ranges::find(commands, command, &CommandInfo::command);
}

void CommandQueue::post(Command command)
{
   _commands.push_back(command);
}

std::vector<Command> CommandQueue::take()
{
   return std::exchange(_commands, {});
}
