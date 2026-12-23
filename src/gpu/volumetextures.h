#ifndef VOLUMETEXTURES_H
#define VOLUMETEXTURES_H

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "core/shadergenerator.h"

/// \brief GPU copies (3D textures) of the sculpted objects' volumes. Generated Live code samples voxel object i of
/// GeneratedScene::volume_object_ids from texture unit first_volume_texture_unit + i; every program that runs scene code
/// calls bind() with its code first.
///
/// One texture per object: a new revision of its volume uploads only the bricks that changed, so a sculpt stroke sends
/// a few kilobytes per frame. The textures are shared by all programs of the process (shared GL contexts).
class VolumeTextures
{
public:
   /// \brief returns the textures of this process; use them only while a GL context is current.
   static VolumeTextures& shared();

   VolumeTextures(const VolumeTextures&) = delete;
   VolumeTextures& operator=(const VolumeTextures&) = delete;

   /// \brief uploads the code's volumes that are new or changed and binds them to their texture units.
   void bind(const GeneratedScene& scene);

   /// \brief binds the volumes of these objects in this order, and their surface colours, uploading what changed.
   void bind(
      const std::vector<int>& object_ids,
      const std::vector<std::shared_ptr<const VoxelVolume>>& volumes,
      const std::vector<SculptSurfaceColors>& colors = {}
   );

   /// \brief shows the masks of sculpted objects (darker) in every picture from now on; the editor does, renders for
   /// files do not.
   void setShowMasks(bool show);

   /// \brief frees every texture; call before the GL context goes away.
   void release();

private:
   VolumeTextures() = default;

   struct Texture
   {
      unsigned int name = 0;
      glm::ivec3 size{0};
      uint64_t revision = 0;
      std::vector<std::shared_ptr<const VoxelVolume::Brick>> bricks;  //!< what the texture holds, to find changed bricks
      uint64_t last_use = 0;
   };

   void update(Texture& texture, const VoxelVolume& volume);

   /// \brief an object's surface colours (SculptSurfaceColors) as an RGBA texture on its volume's grid.
   struct ColorTexture
   {
      unsigned int name = 0;
      glm::ivec3 size{0};
      std::vector<std::shared_ptr<const SparseGrid<std::uint8_t>::Brick>> mask;    //!< the mask bricks the texture holds
      std::vector<std::shared_ptr<const SparseGrid<std::uint32_t>::Brick>> paint;  //!< the paint bricks it holds
      bool shows_mask = false;
      uint64_t last_use = 0;
   };

   void update(ColorTexture& texture, const SculptSurfaceColors& colors);

   std::unordered_map<int, Texture> _textures;     //!< by object id
   std::unordered_map<int, ColorTexture> _colors;  //!< by object id
   bool _show_masks = false;
   uint64_t _use_counter = 0;
};

#endif  // VOLUMETEXTURES_H
