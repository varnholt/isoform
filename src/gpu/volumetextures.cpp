#include "gpu/volumetextures.h"

#include <algorithm>

#include "gpu/gl.h"

namespace
{
// textures of objects no code has bound for a while are freed once there are more than this many
constexpr std::size_t kept_textures = 32;
}  // namespace

VolumeTextures& VolumeTextures::shared()
{
   // never destroyed: the GL context may be gone at exit, and the driver frees the textures with it
   static auto* textures = new VolumeTextures();
   return *textures;
}

void VolumeTextures::bind(const GeneratedScene& scene)
{
   bind(scene.volume_object_ids, scene.volumes);
}

void VolumeTextures::bind(const std::vector<int>& object_ids, const std::vector<std::shared_ptr<const VoxelVolume>>& volumes)
{
   const auto count = std::min(object_ids.size(), volumes.size());
   for (std::size_t i = 0; i < count; ++i)
   {
      if (!volumes[i])
      {
         continue;
      }
      Texture& texture = _textures[object_ids[i]];
      texture.last_use = ++_use_counter;
      if (texture.revision != volumes[i]->revision)
      {
         update(texture, *volumes[i]);
      }
      glBindTextureUnit(static_cast<GLuint>(first_volume_texture_unit + static_cast<int>(i)), texture.name);
   }

   while (_textures.size() > kept_textures)
   {
      const auto oldest = std::min_element(
         _textures.begin(), _textures.end(), [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; }
      );
      glDeleteTextures(1, &oldest->second.name);
      _textures.erase(oldest);
   }
}

void VolumeTextures::release()
{
   for (auto& [id, texture] : _textures)
   {
      glDeleteTextures(1, &texture.name);
   }
   _textures.clear();
}

void VolumeTextures::update(Texture& texture, const VoxelVolume& volume)
{
   if ((texture.name == 0) || (texture.size != volume.size))
   {
      if (texture.name != 0)
      {
         glDeleteTextures(1, &texture.name);
      }
      glCreateTextures(GL_TEXTURE_3D, 1, &texture.name);
      glTextureStorage3D(texture.name, 1, GL_R32F, volume.size.x, volume.size.y, volume.size.z);
      glTextureParameteri(texture.name, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture.name, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_R, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      texture.size = volume.size;
      texture.bricks.assign(volume.bricks.size(), nullptr);
   }
   const glm::ivec3 count = volume.brickCount();
   constexpr int brick = VoxelVolume::brick_size;
   for (int bz = 0; bz < count.z; ++bz)
   {
      for (int by = 0; by < count.y; ++by)
      {
         for (int bx = 0; bx < count.x; ++bx)
         {
            const auto index = static_cast<std::size_t>(bx + count.x * (by + count.y * bz));
            if (texture.bricks[index] == volume.bricks[index])
            {
               continue;
            }
            glTextureSubImage3D(
               texture.name, 0, bx * brick, by * brick, bz * brick, brick, brick, brick, GL_RED, GL_FLOAT, volume.bricks[index]->data()
            );
            texture.bricks[index] = volume.bricks[index];
         }
      }
   }
   texture.revision = volume.revision;
}
