#ifndef SCULPTLAYERS_H
#define SCULPTLAYERS_H

#include <memory>
#include <string>
#include <vector>

#include "core/sparsegrid.h"
#include "core/voxelvolume.h"

/// \brief one sculpt layer, like a ZBrush layer: the change its strokes made to the distances, which can be shown
/// weaker, stronger or not at all without touching the strokes on other layers.
struct SculptLayer
{
   std::string name;
   float strength = 1.0f;  //!< 0 leaves the layer out, 1 shows it as sculpted, more exaggerates it, less than 0 turns it over
   bool visible = true;
   SparseGrid<float> delta;  //!< added to the base's distances (times the strength); bricks with no change are empty
};

/// \brief the layers of a sculpt object. With no layers the object's volume is all there is; with layers, the volume
/// is the base plus every visible layer times its strength, and strokes go into the active layer.
struct SculptLayers
{
   std::shared_ptr<const VoxelVolume> base;  //!< the sculpt without any layer; set while there are layers
   std::vector<SculptLayer> layers;          //!< bottom to top (the order only matters for the list)
   int active = -1;                          //!< the layer strokes go into; -1: the base
};

constexpr float min_layer_strength = -1.0f;
constexpr float max_layer_strength = 2.0f;

/// \brief functions that keep an object's volume equal to its base plus its layers. Each takes the layers and the
/// object's volume, and replaces the volume with a new one (a new revision) when the change shows.
namespace sculptlayers
{
/// \brief adds an empty layer on top and makes it the active one; returns its index.
int add(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, const std::string& name);

/// \brief removes a layer and what it changed.
void remove(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index);

/// \brief moves a layer into the base as it shows now (its strength, nothing when hidden) and removes it.
void merge(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index);

/// \brief changes a layer's strength or visibility.
void setStrength(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index, float strength);
void setVisible(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index, bool visible);

/// \brief returns the index of the layer with this name, or -1.
int find(const SculptLayers& layers, const std::string& name);

/// \brief gets the active layer ready for a stroke: like ZBrush's recording, it shows at full strength while it is
/// sculpted, so the brush feels the same on every layer. Call before the stroke starts.
void prepareStroke(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume);

/// \brief files a finished stroke under the active layer (or the base): before is the volume the stroke started from,
/// after the volume it left, which becomes the object's volume. A stroke that grew the grid grows the base and
/// every layer with it.
void recordStroke(
   SculptLayers& layers,
   std::shared_ptr<const VoxelVolume>& volume,
   const VoxelVolume& before,
   std::shared_ptr<const VoxelVolume> after
);

/// \brief samples the base and every layer again with another cell size (Detail in the Properties panel).
void resample(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, float cell_size);

/// \brief returns the base plus every visible layer times its strength.
std::shared_ptr<const VoxelVolume> compose(const SculptLayers& layers);

/// \brief returns a layer's change as a full volume (zero where it changed nothing), e.g. to save it.
VoxelVolume deltaVolume(const SparseGrid<float>& delta, const VoxelVolume& layout);

/// \brief returns the change held by a full volume as a layer's grid; bricks that are all zero stay empty.
SparseGrid<float> deltaFrom(const VoxelVolume& volume);
}  // namespace sculptlayers

#endif  // SCULPTLAYERS_H
