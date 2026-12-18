#ifndef CREATEPANEL_H
#define CREATEPANEL_H

#include "editor/editorcontext.h"

/// \brief the primitive library as a grid of buttons by category, like the Create panel of 3ds Max.
///
/// A click creates the primitive at the focus point and selects it, so its parameters show right away
/// in the Modify panel. A toggle at the top chooses whether new shapes add, subtract or intersect;
/// Alt+click and Ctrl+click do the same for a single click.
class CreatePanel
{
public:
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

private:
   bool primitiveButton(const NodeType& type, float width);
   BooleanMode drawModeToggle();

   BooleanMode _create_mode = BooleanMode::Union;  //!< the visible "create as" choice; Alt and Ctrl override it per click
};

#endif  // CREATEPANEL_H
