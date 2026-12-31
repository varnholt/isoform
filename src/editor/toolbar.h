#ifndef TOOLBAR_H
#define TOOLBAR_H

#include <vector>

#include "editor/editorcontext.h"

/// \brief the row of buttons under the menu bar: the things people do all the time, each with its name on it.
///
/// Everything else is one click away in a named list (Tools, Display, Export) or in Find; the tooltips name the
/// shortcuts. When the window is too narrow,
/// e.g. at a large interface size, whole groups of buttons wrap onto another row instead of being cut off.
class Toolbar
{
public:
   /// \brief returns the toolbar's height in pixels, for as many rows as the last frame needed.
   float height() const;

   /// \brief draws the toolbar across the top of the window.
   void draw(EditorContext& context);

private:
   /// \brief ends the group drawn so far and starts the next one, on a new row when it would not fit.
   void startGroup();

   /// \brief stores the width of the group that just ended, for the next frame's wrapping.
   void endGroup();

   std::vector<float> _group_widths;  //!< measured in the last frame; a group's width is known only once drawn
   int _group = 0;
   float _group_start = 0.0f;
   int _rows = 1;
   int _rows_drawn = 1;
};

#endif  // TOOLBAR_H
