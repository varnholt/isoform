#pragma once
#include <memory>
#include <string>
#include <vector>

/// \brief the textures of a scene's image layers (GeneratedScene::images), bound where the scene code reads them:
/// image i on texture unit i + 2 (layer_image_i). Use only while a GL context is current.
class ImageTextures
{
public:
   using Images = std::vector<std::shared_ptr<const std::string>>;

   ImageTextures() = default;
   ~ImageTextures();
   ImageTextures(const ImageTextures&) = delete;
   ImageTextures& operator=(const ImageTextures&) = delete;

   /// \brief decodes and uploads \p images unless they are the ones uploaded last; an image that does not decode
   /// becomes one transparent texel.
   void upload(const Images& images);

   /// \brief binds the uploaded images to their texture units.
   void bind() const;

private:
   Images _images;
   std::vector<unsigned int> _textures;
};
