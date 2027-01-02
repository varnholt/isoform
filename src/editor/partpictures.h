#ifndef PARTPICTURES_H
#define PARTPICTURES_H

#include <imgui.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "core/userparts.h"
#include "editor/logwindow.h"
#include "editor/tilepicture.h"
#include "gpu/partpreview.h"

/// \brief the pictures on the tiles of the Create and Parts panels, all in the icon style chosen in the View menu.
///
/// Those of everything that comes with Isoform are built in. The user's own shapes are drawn while they are in sight,
/// one at a time, and kept on disk until the shape changes.
class PartPictures
{
public:
   /// \brief waits with drawing new pictures, e.g. while the viewport builds its own program.
   void hold(bool held);

   /// \brief reads or draws the missing pictures of the user's own shapes; call it every frame they are shown.
   /// \param parts the parts behind those of the shown ones that are the user's own
   void prepare(const NodeLibrary& library, LogWindow& log, const std::vector<const NodeType*>& shown, const UserParts* parts = nullptr);

   /// \brief draws the picture of a tile into a square; nothing while there is none yet.
   /// \param id a node's id or one of the names in namespace tilesubject
   void draw(ImDrawList* target, const std::string& id, const ImVec2& min, float side);

   /// \brief returns true while a picture in sight is being drawn, so the editor needs frames without input.
   bool isBusy() const;

private:
   void forgetChanged(const NodeLibrary& library);
   void finish(const NodeLibrary& library, LogWindow& log);

   PartPreview _preview;
   std::filesystem::path _folder;  //!< keeps the pictures of the user's shapes; empty when there is no place for them
   bool _initialized = false;
   bool _held = false;
   int _library_revision = -1;
   std::map<std::string, TilePicture> _tiles;
   std::map<std::string, std::string> _codes;  //!< the user's shapes that were looked for, as files, and parts, as revisions
   std::string _drawing;                       //!< the shape whose picture is under way; it is finished before the next one starts
   std::string _drawing_name;
   std::string _drawing_code;  //!< goes into _codes when it is done
   std::filesystem::path _drawing_file;
   int _busy_frame = -1;                             //!< the last frame that left something to do
   int _refined_frame = -1;                          //!< the frame _refining counts for
   std::chrono::steady_clock::duration _refining{};  //!< spent in that frame on making tiles ready
};

#endif  // PARTPICTURES_H
