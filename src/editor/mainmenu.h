#ifndef MAINMENU_H
#define MAINMENU_H

#include <filesystem>
#include <optional>

#include "editor/editorcontext.h"

/// \brief a menu item that posts a command, with its icon and shortcut, as every menu shows it.
void commandMenuItem(EditorContext& context, Command command, bool selected = false, bool enabled = true);

/// \brief the menu bar. Menu items post commands; every item shows its shortcut.
class MainMenu
{
public:
   /// \brief draws the menu bar.
   /// \return a recent file the user picked to open
   std::optional<std::filesystem::path> draw(EditorContext& context, bool viewport_maximized);

private:
   void createMenu(EditorContext& context);
   void appearanceMenu(EditorContext& context);
};

#endif  // MAINMENU_H
