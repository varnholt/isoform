#ifndef COMMANDS_H
#define COMMANDS_H

#include <vector>

/// \brief everything the menu, the toolbar and the keyboard can ask the editor to do.
enum class Command
{
   NewScene,
   OpenScene,
   SaveScene,
   SaveSceneAs,
   Quit,
   Undo,
   Redo,
   Group,
   Ungroup,
   Duplicate,
   SaveAsPart,
   Delete,
   SelectAll,
   InvertSelection,
   SelectNone,
   ToolSelect,
   ToolMove,
   ToolRotate,
   ToolScale,
   ToggleGizmoSpace,
   ToggleSnap,
   ViewPerspective,
   ViewTop,
   ViewBottom,
   ViewFront,
   ViewLeft,
   ZoomExtents,
   ZoomSelected,
   MaximizeViewport,
   ToggleGrid,
   ToggleCameraGuides,
   AddSky,
   AddWater,
   ToggleDraftShading,
   ToggleDraftWhileDragging,
   ToggleMatcap,
   ToggleCostView,
   ToggleSurfaceCheck,
   TogglePrintChecks,
   ExportShadertoy,
   ExportStl,
   PrintLayout,
   ShowCreator,
   ShowRetopology,
   ToggleReferences,
   ToggleTimeline,
   ShowFinder,
   ShowLog,
   ShowShortcuts,
   ShowAbout,
   ShowHowTo,
   ResetLayout,
};

/// \brief how a command is presented: its name, icon and keyboard shortcut text.
struct CommandInfo
{
   Command command;
   const char* label;
   const char* icon;      //!< Font Awesome glyph or empty
   const char* shortcut;  //!< as shown to the user, empty when there is none
   const char* menu;      //!< the menu it lives in, for Find, e.g. "View > Display"
   const char* keywords;  //!< other words people look for it by, such as its name in other programs
};

/// \brief returns the presentation of a command.
const CommandInfo& commandInfo(Command command);

/// \brief returns every command, in menu order, for the shortcut overview.
const std::vector<CommandInfo>& allCommands();

/// \brief the queue panels post commands into; the editor runs them after drawing the frame.
class CommandQueue
{
public:
   /// \brief asks for a command to run at the end of the frame.
   void post(Command command);

   /// \brief returns and clears the posted commands.
   std::vector<Command> take();

private:
   std::vector<Command> _commands;
};

#endif  // COMMANDS_H
