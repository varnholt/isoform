#ifndef PARTPREVIEW_H
#define PARTPREVIEW_H

#include <filesystem>
#include <glm/vec3.hpp>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"
#include "gpu/boundsmeasurement.h"
#include "gpu/cellsamplercache.h"
#include "gpu/viewportrenderer.h"

/// \brief how the user turned a picture, starting from the view it is drawn in.
struct PreviewTurn
{
   float yaw = 0.0f;    //!< radians, around the vertical
   float pitch = 0.0f;  //!< radians, upwards
   float zoom = 1.0f;   //!< above 1 is closer
   bool operator==(const PreviewTurn&) const = default;
};

/// \brief a small picture of every ready-made part, drawn once by the viewport's renderer and kept on disk.
///
/// The camera is placed by measuring the part's distance field, so any part fills its picture, also the user's own.
/// A picture is found again by a key made of everything it depends on: the part's code and values, the look, the view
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

   /// \brief draws the part of the last picture again, seen from another side.
   /// \return the texture, or 0 when nothing was drawn yet
   unsigned int turn(const std::string& part_id, const PreviewTurn& turn);

   /// \brief returns the compiler log when the last poll() returned 0 because the part's code does not compile.
   const std::string& error() const;

   /// \brief returns how many pictures were drawn, not counting those read from disk.
   int drawnCount() const;

   /// \brief forgets the textures, e.g. when the library changed; pictures on disk stay.
   void clear();

private:
   enum class Step
   {
      MeasureUpright,  //!< tells whether the part is long and leans
      MeasureInView,   //!< the part turned to the camera's axes, so its box is what the picture must hold
      Draw,
   };

   void measure(const NodeLibrary& library, Step step);
   unsigned int keep(const std::string& part_id, const std::vector<unsigned char>& rgba);

   ViewportRenderer _renderer;
   std::filesystem::path _folder;
   std::map<std::string, unsigned int> _textures;
   std::string _pending;
   std::filesystem::path _pending_file;
   /// where a picture is seen from
   struct View
   {
      glm::vec3 centre{0.0f};
      glm::vec3 direction{0.0f, -1.0f, 0.0f};  //!< from the centre to the camera, unit length
      float distance = 0.0f;
   };
   static View frame(const Bounds& box, const glm::vec3& direction, float room);
   static ViewportCamera camera(const View& view, const PreviewTurn& turn);

   View _view;
   std::optional<View> _drawn_view;  //!< of the scene the renderer holds
   std::string _error;
   Step _step = Step::Draw;
   Scene _scene;
   int _object_id = 0;
   glm::vec3 _lean{0.0f};
   CellSamplerCache _programs;
   std::optional<BoundsMeasurement> _measurement;
   int _drawn = 0;
   bool _ready = false;
};

#endif  // PARTPREVIEW_H
