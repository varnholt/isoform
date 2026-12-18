#ifndef TOOLBAR_H
#define TOOLBAR_H

#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"

/// \brief the row of buttons under the menu bar: files, undo, transform tools, snapping, views and export.
///
/// Every keyboard shortcut has a button here too; the tooltips name the shortcut.
class Toolbar
{
public:
   /// \brief returns the toolbar's height in pixels.
   static float height();

   /// \brief draws the toolbar across the top of the window.
   void draw(EditorContext& context, ViewPreset view, bool viewport_maximized);
};

#endif  // TOOLBAR_H
