#ifndef MAINMENU_H
#define MAINMENU_H

#include <filesystem>
#include <optional>

#include "editor/editorcontext.h"

/// \brief the menu bar. Menu items post commands; every item shows its shortcut.
class MainMenu
{
public:
   /// \brief draws the menu bar.
   /// \return a recent file the user picked to open
   std::optional<std::filesystem::path> draw(EditorContext& context, bool viewport_maximized);

private:
   void item(EditorContext& context, Command command, bool selected = false, bool enabled = true);
   void createMenu(EditorContext& context);
   void appearanceMenu(EditorContext& context);
};

#endif  // MAINMENU_H
