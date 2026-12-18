#ifndef STATUSBAR_H
#define STATUSBAR_H

#include <string>

#include "editor/editorcontext.h"

/// \brief the line at the bottom: current tool, selection, what the keys do now, and hints for what is under the mouse.
class StatusBar
{
public:
   /// \brief returns the status bar's height in pixels.
   static float height();

   /// \brief draws the bar; message is extra text such as export progress, shown on the right.
   void draw(const EditorContext& context, const std::string& message);
};

#endif  // STATUSBAR_H
