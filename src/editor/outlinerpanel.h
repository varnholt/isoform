#ifndef OUTLINERPANEL_H
#define OUTLINERPANEL_H

#include <array>
#include <optional>
#include <set>

#include "editor/editorcontext.h"

/// \brief the scene tree. Every row shows how the object combines with the ones above it.
///
/// A row reads: fold arrow, visibility eye, operation badge (green Add, red Subtract, blue Intersect; the
/// first child of a group is the base and has none), icon and name. Rows reorder and reparent by drag
/// and drop: a line means "between", a frame around a group means "into".
class OutlinerPanel
{
public:
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

private:
   struct Move
   {
      int id;
      int parent_id;
      int index;
   };

   void drawHeader(EditorContext& context);
   /// \brief the sky, the water and the final picture: parts of the scene that are no objects.
   void drawSurroundings(EditorContext& context);
   static float surroundingsHeight();
   void drawObject(EditorContext& context, const SceneObject& object, int depth, int parent_id, int index);
   void drawRowContents(EditorContext& context, const SceneObject& object, float row_height);
   void dropTarget(EditorContext& context, const SceneObject& object, int parent_id, int index, float indent);
   void contextMenu(EditorContext& context, const SceneObject& object);
   void drawRename(EditorContext& context, const SceneObject& object);
   void startRename(const SceneObject& object);

   /// \brief opens the groups around a newly selected object and scrolls to its row.
   void followSelection(EditorContext& context);

   std::set<int> _collapsed;
   int _followed_id = -1;  //!< the selected object the list last scrolled to
   int _scroll_to_id = -1;
   int _renaming_id = -1;
   bool _focus_rename = false;
   std::array<char, 256> _rename_buffer{};
   std::optional<Move> _pending_move;
};

#endif  // OUTLINERPANEL_H
