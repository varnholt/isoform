#ifndef LIBRARYPANEL_H
#define LIBRARYPANEL_H

#include <set>
#include <string>
#include <vector>

#include "core/partsearch.h"
#include "editor/editorcontext.h"
#include "gpu/partpreview.h"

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
   void preparePictures(EditorContext& context, const std::vector<partsearch::Match>& shown);
   void drawTile(EditorContext& context, const partsearch::Match& match, float width);

   PartPreview _preview;
   bool _initialized = false;
   int _library_revision = -1;
   std::string _search;
   std::string _group;             //!< a part group, one of the two lists below, or empty for all
   std::set<std::string> _failed;  //!< parts whose picture could not be drawn, so they are not retried every frame
};

#endif  // LIBRARYPANEL_H
