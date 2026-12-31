#include "editor/commands.h"

#include <IconsFontAwesome6.h>

#include <algorithm>
#include <utility>

const std::vector<CommandInfo>& allCommands()
{
   static const std::vector<CommandInfo> commands{
      {Command::NewScene, "New", ICON_FA_FILE, "Ctrl+N"},
      {Command::OpenScene, "Open...", ICON_FA_FOLDER_OPEN, "Ctrl+O"},
      {Command::SaveScene, "Save", ICON_FA_FLOPPY_DISK, "Ctrl+S"},
      {Command::SaveSceneAs, "Save as...", ICON_FA_FILE_PEN, "Ctrl+Shift+S"},
      {Command::Quit, "Exit", ICON_FA_RIGHT_FROM_BRACKET, "Alt+F4"},
      {Command::Undo, "Undo", ICON_FA_ARROW_ROTATE_LEFT, "Ctrl+Z"},
      {Command::Redo, "Redo", ICON_FA_ARROW_ROTATE_RIGHT, "Ctrl+Y"},
      {Command::Group, "Group", ICON_FA_OBJECT_GROUP, "Ctrl+G"},
      {Command::Ungroup, "Ungroup", ICON_FA_OBJECT_UNGROUP, "Ctrl+Shift+G"},
      {Command::Duplicate, "Duplicate", ICON_FA_CLONE, "Ctrl+D"},
      {Command::Delete, "Delete", ICON_FA_TRASH_CAN, "Del"},
      {Command::SelectAll, "Select all", ICON_FA_CHECK_DOUBLE, "Ctrl+A"},
      {Command::InvertSelection, "Invert selection", ICON_FA_RIGHT_LEFT, "Ctrl+I"},
      {Command::SelectNone, "Select none", ICON_FA_BAN, "Esc"},
      {Command::ToolSelect, "Select", ICON_FA_ARROW_POINTER, "Q"},
      {Command::ToolMove, "Move", ICON_FA_UP_DOWN_LEFT_RIGHT, "W"},
      {Command::ToolRotate, "Rotate", ICON_FA_ROTATE, "E"},
      {Command::ToolScale, "Scale", ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER, "R"},
      {Command::ToggleGizmoSpace, "Local / world axes", ICON_FA_GLOBE, "X"},
      {Command::ToggleSnap, "Snap", ICON_FA_MAGNET, "S"},
      {Command::ViewPerspective, "Perspective", ICON_FA_CUBE, "P"},
      {Command::ViewTop, "Top", ICON_FA_SQUARE_CARET_UP, "T"},
      {Command::ViewBottom, "Bottom", ICON_FA_SQUARE_CARET_DOWN, "B"},
      {Command::ViewFront, "Front", ICON_FA_SQUARE_FULL, "F"},
      {Command::ViewLeft, "Left", ICON_FA_SQUARE_CARET_LEFT, "L"},
      {Command::ZoomExtents, "Zoom extents", ICON_FA_EXPAND, "Z"},
      {Command::ZoomSelected, "Zoom selected", ICON_FA_CROSSHAIRS, "Shift+Z"},
      {Command::MaximizeViewport, "Maximize viewport", ICON_FA_MAXIMIZE, "Alt+W"},
      {Command::ToggleGrid, "Grid", ICON_FA_TABLE_CELLS, "G"},
      {Command::ToggleCameraGuides, "Camera guides", ICON_FA_CAMERA, ""},
      {Command::ToggleSky, "Sky and sun", ICON_FA_CLOUD_SUN, ""},
      {Command::ToggleWater, "Water", ICON_FA_WATER, ""},
      {Command::ToggleDraftShading, "Draft shading", ICON_FA_FEATHER, "D"},
      {Command::ToggleDraftWhileDragging, "Draft while dragging", ICON_FA_FEATHER_POINTED, ""},
      {Command::ToggleMatcap, "MatCap shading", ICON_FA_CIRCLE_HALF_STROKE, "M"},
      {Command::ToggleCostView, "Render cost heat map", ICON_FA_FIRE, ""},
      {Command::ToggleSurfaceCheck, "Surface checker", ICON_FA_CHESS_BOARD, ""},
      {Command::TogglePrintChecks, "Print checks", ICON_FA_TRIANGLE_EXCLAMATION, ""},
      {Command::ExportShadertoy, "Shadertoy...", ICON_FA_CODE, "Ctrl+E"},
      {Command::ExportStl, "STL for 3D printing...", ICON_FA_PRINT, "Ctrl+Shift+E"},
      {Command::PrintLayout, "Prepare print plates...", ICON_FA_BOXES_STACKED, ""},
      {Command::ShowCreator, "Creator: your own shapes and materials...", ICON_FA_WAND_MAGIC_SPARKLES, ""},
      {Command::ShowLog, "Log", ICON_FA_LIST, ""},
      {Command::ShowShortcuts, "Keyboard shortcuts", ICON_FA_KEYBOARD, "F1"},
      {Command::ResetLayout, "Reset layout", ICON_FA_WINDOW_RESTORE, ""},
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
