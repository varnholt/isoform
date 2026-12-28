#ifndef PARTPREVIEW_H
#define PARTPREVIEW_H

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "gpu/viewportrenderer.h"

/// \brief a small picture of every ready-made part, drawn once by the viewport's renderer and kept on disk.
///
/// A picture is found again by a key made of everything it depends on: the part's code and values, the look, the camera
/// and the drawing code. So the next start draws nothing, and a change draws only the parts it concerns.
class PartPreview
{
public:
   static constexpr int pixels = 256;

   PartPreview() = default;
   ~PartPreview();
   PartPreview(const PartPreview&) = delete;
   PartPreview& operator=(const PartPreview&) = delete;

   /// \brief the folder in the user's cache where the pictures are kept; empty when there is none (the browser version).
   static std::filesystem::path userFolder();

   /// \brief creates the renderer; needs a current OpenGL context.
   /// \param folder where pictures are kept; empty keeps them only until the program ends
   bool initialize(const std::filesystem::path& folder, std::string& error);

   /// \brief gets one part's picture from disk or draws it. Call it again while it returns nothing: the drawing program is
   /// still being built in the background.
   /// \return the texture (origin bottom left), or 0 when it cannot be drawn
   std::optional<unsigned int> poll(const NodeLibrary& library, const NodeType& part);

   /// \brief returns the picture of a part, or 0 when there is none yet.
   unsigned int texture(const std::string& part_id) const;

   /// \brief returns how many pictures were drawn, not counting those read from disk.
   int drawnCount() const;

   /// \brief forgets the textures, e.g. when the library changed; pictures on disk stay.
   void clear();

private:
   unsigned int keep(const std::string& part_id, const std::vector<unsigned char>& rgba);

   ViewportRenderer _renderer;
   std::filesystem::path _folder;
   std::map<std::string, unsigned int> _textures;
   std::string _pending;
   std::filesystem::path _pending_file;
   ViewportCamera _camera;
   int _drawn = 0;
   bool _ready = false;
};

#endif  // PARTPREVIEW_H
