#ifndef PARTPREVIEW_H
#define PARTPREVIEW_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>

#include "core/iconpicture.h"
#include "core/nodelibrary.h"
#include "core/tilesubject.h"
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

/// \brief draws what a tile shows with the viewport's renderer, without colours (see iconpicture), one tile at a time.
///
/// The camera is placed by measuring the distance field, so any shape fills its picture, also the user's own.
class PartPreview
{
public:
   static constexpr int pixels = 512;

   /// \brief creates the renderer; needs a current OpenGL context.
   bool initialize(std::string& error);

   /// \brief begins with a subject; one that is under way is dropped.
   void start(TileSubject subject, const NodeLibrary& library);

   /// \brief goes on with the subject. Call it again while it returns nothing: the drawing program is still being built in
   /// the background.
   /// \return true once picture() shows the subject, false when it cannot be drawn
   std::optional<bool> poll(const NodeLibrary& library);

   /// \brief draws the last subject again, seen from another side.
   void draw(const PreviewTurn& turn);

   /// \brief the last picture drawn; empty before the first.
   const iconpicture::Picture& picture() const;

   /// \brief returns the compiler log when the last poll() returned false because the subject's code does not compile.
   const std::string& error() const;

private:
   enum class Step
   {
      MeasureUpright,  //!< tells whether the part is long and leans
      MeasureInView,   //!< the part turned to the camera's axes, so its box is what the picture must hold
      Draw,
   };

   /// where a picture is seen from
   struct View
   {
      glm::vec3 centre{0.0f};
      glm::vec3 direction{0.0f, -1.0f, 0.0f};  //!< from the centre to the camera, unit length
      float distance = 0.0f;
      float half_above = 0.0f;  //!< above 0: straight from above without perspective, reaching this far to each side
   };
   static View frame(const Bounds& box, const glm::vec3& direction, float room);
   static ViewportCamera camera(const View& view, const PreviewTurn& turn);

   void measure(const NodeLibrary& library, Step step);

   ViewportRenderer _renderer;
   TileSubject _subject;
   View _view;
   bool _drawn = false;  //!< the renderer holds a scene to draw()
   bool _cut = false;    //!< the subject has no end, so it is shown cut to a block
   std::string _error;
   Step _step = Step::Draw;
   glm::vec3 _lean{0.0f};
   CellSamplerCache _programs;
   std::optional<BoundsMeasurement> _measurement;
   iconpicture::Picture _picture;
   bool _ready = false;
};

#endif  // PARTPREVIEW_H
