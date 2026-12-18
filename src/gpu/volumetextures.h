#ifndef VOLUMETEXTURES_H
#define VOLUMETEXTURES_H

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/scene.h"

/// \brief GPU copies (3D textures) of the scene's voxel objects. Generated Live code samples voxel object i of
/// GeneratedScene::volume_object_ids from texture unit i; every program that runs scene code binds them first.
class VolumeTextures
{
public:
   VolumeTextures();
   ~VolumeTextures();
   VolumeTextures(const VolumeTextures&) = delete;
   VolumeTextures& operator=(const VolumeTextures&) = delete;

   /// \brief uploads volumes that are new or changed (by revision) and frees those no longer in the scene.
   void sync(const Scene& scene);

   /// \brief binds the textures of these voxel objects to texture units 0, 1, 2, ... in this order.
   void bind(const std::vector<int>& volume_object_ids) const;

private:
   struct Texture
   {
      unsigned int name = 0;
      uint64_t revision = 0;
   };
   std::unordered_map<int, Texture> _textures;
};

#endif  // VOLUMETEXTURES_H
