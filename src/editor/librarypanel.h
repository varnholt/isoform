#ifndef LIBRARYPANEL_H
#define LIBRARYPANEL_H

#include <string>
#include <vector>

#include "core/partsearch.h"
#include "editor/editorcontext.h"

/// \brief the ready-made parts (screws, nuts, ...) as pictures: search by name, tag, group or size, or browse a group.
///
/// A click creates the part at the focus point, dragging drops it where it is let go. A size in the search ("m8")
/// is the size the part gets.
class LibraryPanel
{
public:
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

private:
   void drawGroups(const std::vector<std::string>& groups);
   std::vector<partsearch::Match> shownParts(const EditorContext& context) const;
   void ownPartMenu(EditorContext& context, const std::string& id);
   void drawTile(EditorContext& context, const partsearch::Match& match, float width);

   std::string _search;
   std::string _group;  //!< a part group, one of the two lists below, or empty for all
};

#endif  // LIBRARYPANEL_H
