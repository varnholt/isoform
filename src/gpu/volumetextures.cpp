#include "gpu/volumetextures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "gpu/gl.h"

namespace
{
// textures of objects no code has bound for a while are freed once there are more than this many
constexpr std::size_t kept_textures = 32;
// a fully masked surface shows this much of mask_color over its own colour. A dark blue, not grey: lighting brightens a
// dark grey until it reads as plain shading
constexpr float mask_cover = 0.9f;
constexpr std::array<float, 3> mask_color = {0.015f, 0.03f, 0.16f};
}  // namespace

VolumeTextures& VolumeTextures::shared()
{
   // never destroyed: the GL context may be gone at exit, and the driver frees the textures with it
   static auto* textures = new VolumeTextures();
   return *textures;
}

void VolumeTextures::bind(const GeneratedScene& scene)
{
   bind(scene.volume_object_ids, scene.volumes, scene.surface_colors);
}

void VolumeTextures::setShowMasks(bool show)
{
   _show_masks = show;
}

void VolumeTextures::bind(
   const std::vector<int>& object_ids,
   const std::vector<std::shared_ptr<const VoxelVolume>>& volumes,
   const std::vector<SculptSurfaceColors>& colors
)
{
   for (std::size_t i = 0; i < colors.size(); ++i)
   {
      if (!colors[i].volume)
      {
         continue;
      }
      ColorTexture& texture = _colors[colors[i].object_id];
      texture.last_use = ++_use_counter;
      update(texture, colors[i]);
      glBindTextureUnit(static_cast<GLuint>(surfaceColorTextureUnit(static_cast<int>(i))), texture.name);
   }
   while (_colors.size() > kept_textures)
   {
      const auto oldest = std::min_element(
         _colors.begin(), _colors.end(), [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; }
      );
      glDeleteTextures(1, &oldest->second.name);
      _colors.erase(oldest);
   }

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
   for (auto& [id, texture] : _colors)
   {
      glDeleteTextures(1, &texture.name);
   }
   _colors.clear();
}

void VolumeTextures::update(ColorTexture& texture, const SculptSurfaceColors& colors)
{
   const VoxelVolume& volume = *colors.volume;
   const bool fresh = (texture.name == 0) || (texture.size != volume.size);
   if (fresh)
   {
      if (texture.name != 0)
      {
         glDeleteTextures(1, &texture.name);
      }
      glCreateTextures(GL_TEXTURE_3D, 1, &texture.name);
      glTextureStorage3D(texture.name, 1, GL_RGBA8, volume.size.x, volume.size.y, volume.size.z);
      glTextureParameteri(texture.name, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture.name, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(texture.name, GL_TEXTURE_WRAP_R, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      texture.size = volume.size;
      texture.mask.assign(volume.bricks.size(), nullptr);
      texture.paint.assign(volume.bricks.size(), nullptr);
   }
   const bool show = _show_masks && colors.mask.matches(volume);
   const bool redo = fresh || (texture.shows_mask != show);  // a new texture holds no defined values: every brick goes up
   texture.shows_mask = show;
   const glm::ivec3 count = volume.brickCount();
   constexpr int brick = VoxelVolume::brick_size;
   std::vector<std::uint8_t> texels(static_cast<std::size_t>(VoxelVolume::brick_samples) * 4);
   const bool painted = colors.paint.matches(volume);
   for (std::size_t index = 0; index < texture.mask.size(); ++index)
   {
      const auto& mask = show ? colors.mask.bricks[index] : nullptr;
      const auto& paint = painted ? colors.paint.bricks[index] : nullptr;
      if (!redo && (texture.mask[index] == mask) && (texture.paint[index] == paint))
      {
         continue;
      }
      // the shader shows colour * (1 - a) + rgb. The paint replaces the material's colour by its coverage p; over that
      // a masked sample turns towards the mask colour by q: a = 1 - (1 - p)(1 - q), rgb = paint p (1 - q) + mask colour q
      for (std::size_t i = 0; i < static_cast<std::size_t>(VoxelVolume::brick_samples); ++i)
      {
         const float q = (mask ? static_cast<float>((*mask)[i]) / 255.0f : 0.0f) * mask_cover;
         const std::uint32_t value = paint ? (*paint)[i] : 0u;
         const float p = static_cast<float>(value >> 24) / 255.0f;
         for (int channel = 0; channel < 3; ++channel)
         {
            const float painted_channel = static_cast<float>((value >> (8 * channel)) & 0xffu) / 255.0f;
            const float rgb = painted_channel * p * (1.0f - q) + mask_color[static_cast<std::size_t>(channel)] * q;
            texels[i * 4 + static_cast<std::size_t>(channel)] = static_cast<std::uint8_t>(std::lround(rgb * 255.0f));
         }
         texels[i * 4 + 3] = static_cast<std::uint8_t>(std::lround((1.0f - (1.0f - p) * (1.0f - q)) * 255.0f));
      }
      const glm::ivec3 position(
         static_cast<int>(index) % count.x, (static_cast<int>(index) / count.x) % count.y, static_cast<int>(index) / (count.x * count.y)
      );
      glTextureSubImage3D(
         texture.name,
         0,
         position.x * brick,
         position.y * brick,
         position.z * brick,
         brick,
         brick,
         brick,
         GL_RGBA,
         GL_UNSIGNED_BYTE,
         texels.data()
      );
      texture.mask[index] = mask;
      texture.paint[index] = paint;
   }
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
