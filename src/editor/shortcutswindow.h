#ifndef SHORTCUTSWINDOW_H
#define SHORTCUTSWINDOW_H

/// \brief Help > Keyboard Shortcuts: every command with its key, plus the mouse controls.
class ShortcutsWindow
{
public:
   /// \brief opens the window.
   void show();

   /// \brief draws the window when it is open.
   void draw();

private:
   bool _open = false;
};

#endif  // SHORTCUTSWINDOW_H
