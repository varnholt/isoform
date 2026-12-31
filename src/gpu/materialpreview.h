#ifndef MATERIALPREVIEW_H
#define MATERIALPREVIEW_H

#include <map>
#include <string>

#include "core/nodelibrary.h"
#include "core/scene.h"
#include "gpu/viewportrenderer.h"

/// \brief renders a small ball per material, shaded like the viewport, and keeps each image as a texture.
///
/// One renderer serves every ball: it draws a ball, the image is copied into the material's own texture, and
/// the next material reuses the renderer. Each ball needs its own shader compile, so callers render a few
/// per frame at most.
class MaterialPreview
{
public:
   MaterialPreview() = default;
   ~MaterialPreview();
   MaterialPreview(const MaterialPreview&) = delete;
   MaterialPreview& operator=(const MaterialPreview&) = delete;

   /// \brief creates the renderer; needs a current OpenGL 4.5 context.
   bool initialize(std::string& error);

   /// \brief renders the ball of one material at size x size pixels and keeps it.
   /// \return the texture (origin bottom left), or 0 when the material is unknown or its shader fails
   unsigned int render(const NodeLibrary& library, const std::string& material_id, int size);

   // An empty optional means the program is still compiling. Zero indicates a failed build.
   std::optional<unsigned int> pollPreview(const NodeLibrary& library, const std::string& material_id, int size);

   /// \brief draws the ball of the last picture again, seen from another side (angles in radians).
   unsigned int turn(const std::string& material_id, int size, float yaw, float pitch, float zoom);

   /// \brief returns the compiler log when the last pollPreview() returned 0 because the code does not compile.
   const std::string& error() const;

   /// \brief returns the kept texture of a material, or 0 when it was not rendered yet.
   unsigned int texture(const std::string& material_id) const;

   /// \brief drops every kept image, e.g. when the library changed.
   void clear();

private:
   unsigned int drawBall(const std::string& material_id, int size, const ViewportCamera& camera);
   std::string _error;
   std::string _pending;
   ViewportRenderer _renderer;
   std::map<std::string, unsigned int> _textures;
   bool _ready = false;
};

// Own a separate shader queue so browsing presets cannot cancel the live ball.
class LayerPreview
{
public:
   bool request(const NodeLibrary& library, const std::vector<MaterialLayer>& layers, std::string& error);
   std::optional<unsigned int> poll(float yaw, float pitch);

private:
   ViewportRenderer _renderer;
   bool _ready = false;
};

#endif  // MATERIALPREVIEW_H
