#ifndef PARTPICTURES_H
#define PARTPICTURES_H

#include <set>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "editor/logwindow.h"
#include "gpu/partpreview.h"

/// \brief the shaded pictures on the tiles of the Create and Parts panels, drawn one at a time while they are in sight.
class PartPictures
{
public:
   /// \brief waits with drawing new pictures, e.g. while the viewport builds its own program.
   void hold(bool held);

   /// \brief reads or draws the missing pictures of the shown types; call it every frame they are shown.
   void prepare(const NodeLibrary& library, LogWindow& log, const std::vector<const NodeType*>& shown);

   /// \brief returns the picture of a type (origin bottom left), or 0 when there is none, or none yet.
   unsigned int texture(const std::string& type_id) const;

   /// \brief returns true while a picture in sight is being drawn, so the editor needs frames without input.
   bool isBusy() const;

private:
   PartPreview _preview;
   bool _initialized = false;
   bool _held = false;
   int _library_revision = -1;
   std::string _drawing;           //!< the type whose picture is under way; it is finished before the next one starts
   int _drawing_frame = -1;        //!< the last frame that worked on it
   std::set<std::string> _failed;  //!< types without a picture, so they are not retried every frame
};

#endif  // PARTPICTURES_H
