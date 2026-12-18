#ifndef MODIFYPANEL_H
#define MODIFYPANEL_H

#include "editor/editorcontext.h"

/// \brief the selected object's settings, laid out like the 3ds Max Modify panel.
///
/// From top to bottom: name, operation (mode buttons, blend style, its values), the Modifier List, the
/// stack (last modifier on top, the base shape at the bottom), the values of the selected stack entry,
/// then transform and material. Selecting the base entry shows the primitive's own values, so a shape
/// stays editable however many modifiers sit on top of it.
class ModifyPanel
{
public:
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

private:
   void drawToolOptions(EditorContext& context);
   void drawStackProblem(EditorContext& context, const SceneObject& object);
   void drawName(EditorContext& context, SceneObject& object);
   void drawOperation(EditorContext& context, SceneObject& object);
   void drawModifierList(EditorContext& context, SceneObject& object);
   void drawStack(EditorContext& context, SceneObject& object);
   void drawStackEntryValues(EditorContext& context, SceneObject& object);
   void drawTransform(EditorContext& context, SceneObject& object);
   void drawMaterial(EditorContext& context, SceneObject& object);
   bool drawValues(EditorContext& context, NodeInstance& instance);

   int _object_id = -1;
   int _stack_index = -1;  //!< selected stack entry: -1 is the base, otherwise an index into the modifiers
};

#endif  // MODIFYPANEL_H
