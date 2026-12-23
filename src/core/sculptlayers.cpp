#include "core/sculptlayers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "core/sculpt.h"

namespace sculptlayers
{
namespace
{
// a resampled layer brick whose changes all stay below this many millimetres counts as unchanged
constexpr float unchanged_mm = 1e-6f;
constexpr float steep_tolerance = 1e-3f;  // layers adding up to this much over 1 still count as one layer
constexpr int min_repair_passes = 2;
constexpr int max_repair_passes = 24;

bool valid(const SculptLayers& layers, int index)
{
   return (index >= 0) && (index < static_cast<int>(layers.layers.size()));
}

/// \brief brick b of the volume's grid as sample indices: first sample and last sample.
std::pair<glm::ivec3, glm::ivec3> brickSamples(const VoxelVolume& volume, std::size_t brick)
{
   const glm::ivec3 count = volume.brickCount();
   const auto b = static_cast<int>(brick);
   const glm::ivec3 position(b % count.x, (b / count.x) % count.y, b / (count.x * count.y));
   const glm::ivec3 first = position * VoxelVolume::brick_size;
   return {first, first + (VoxelVolume::brick_size - 1)};
}

/// \brief makes the volume what the base and the layers give, and leaves no base behind once the last layer is gone.
void refresh(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume)
{
   if (layers.layers.empty())
   {
      if (layers.base)
      {
         volume = layers.base;
      }
      layers.base.reset();
      layers.active = -1;
      return;
   }
   layers.active = std::clamp(layers.active, -1, static_cast<int>(layers.layers.size()) - 1);
   volume = compose(layers);
}
}  // namespace

std::shared_ptr<const VoxelVolume> compose(const SculptLayers& layers)
{
   const VoxelVolume& base = *layers.base;
   auto result = std::make_shared<VoxelVolume>(base);
   result->revision = nextVoxelRevision();
   // where layers add up to more than one full layer (a strength above 1, below 0, or layers on top of each other) the
   // field gets steeper than a distance and rays would step through the surface; those bricks are repaired below
   glm::ivec3 steep_first(std::numeric_limits<int>::max());
   glm::ivec3 steep_last(std::numeric_limits<int>::min());
   float steep_change = 0.0f;
   for (std::size_t brick = 0; brick < base.bricks.size(); ++brick)
   {
      std::shared_ptr<VoxelVolume::Brick> sum;
      float total_strength = 0.0f;
      float largest_change = 0.0f;
      for (const SculptLayer& layer : layers.layers)
      {
         if (!layer.visible || (layer.strength == 0.0f) || !layer.delta.matches(base) || !layer.delta.bricks[brick])
         {
            continue;
         }
         if (!sum)
         {
            sum = std::make_shared<VoxelVolume::Brick>(*base.bricks[brick]);
         }
         const auto& delta = *layer.delta.bricks[brick];
         for (std::size_t i = 0; i < sum->size(); ++i)
         {
            (*sum)[i] += layer.strength * delta[i];
            largest_change = std::max(largest_change, std::abs(layer.strength * delta[i]));
         }
         // a layer turned over (below 0) is steep against the base on its own
         total_strength += (layer.strength < 0.0f) ? 1.0f - layer.strength : layer.strength;
      }
      if (!sum)
      {
         continue;
      }
      const auto [first, last] = brickSamples(base, brick);
      if (total_strength > 1.0f + steep_tolerance)
      {
         steep_first = glm::min(steep_first, first);
         steep_last = glm::max(steep_last, last);
         steep_change = std::max(steep_change, largest_change * (total_strength - 1.0f) / total_strength);
      }
      // a layer can only add inside samples here; the box may stay larger than needed where it took some away
      includeInside(*result, first, last, sum->data());
      result->bricks[brick] = std::move(sum);
   }
   if (glm::all(glm::lessThanEqual(steep_first, steep_last)))
   {
      // each pass mends one more cell outward from the surface; the steepness reaches as far as the extra change
      const int passes = std::clamp(static_cast<int>(std::ceil(steep_change / base.cell_size)), min_repair_passes, max_repair_passes);
      return sculpt::repairedBox(*result, steep_first, steep_last, passes);
   }
   return result;
}

int add(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, const std::string& name)
{
   if (!layers.base)
   {
      layers.base = volume;
   }
   SculptLayer layer;
   layer.name = name;
   layer.delta = SparseGrid<float>::matching(*layers.base);
   layers.layers.push_back(std::move(layer));
   layers.active = static_cast<int>(layers.layers.size()) - 1;
   return layers.active;
}

void remove(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index)
{
   if (!valid(layers, index))
   {
      return;
   }
   layers.layers.erase(layers.layers.begin() + index);
   if (layers.active >= index)
   {
      --layers.active;
   }
   refresh(layers, volume);
}

void merge(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index)
{
   if (!valid(layers, index))
   {
      return;
   }
   // the base becomes what it is with only this layer on top
   SculptLayers only;
   only.base = layers.base;
   only.layers.push_back(layers.layers[static_cast<std::size_t>(index)]);
   layers.base = compose(only);
   layers.layers.erase(layers.layers.begin() + index);
   if (layers.active >= index)
   {
      --layers.active;
   }
   refresh(layers, volume);
}

void setStrength(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index, float strength)
{
   if (!valid(layers, index))
   {
      return;
   }
   layers.layers[static_cast<std::size_t>(index)].strength = std::clamp(strength, min_layer_strength, max_layer_strength);
   refresh(layers, volume);
}

void setVisible(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, int index, bool visible)
{
   if (!valid(layers, index))
   {
      return;
   }
   layers.layers[static_cast<std::size_t>(index)].visible = visible;
   refresh(layers, volume);
}

int find(const SculptLayers& layers, const std::string& name)
{
   for (std::size_t i = 0; i < layers.layers.size(); ++i)
   {
      if (layers.layers[i].name == name)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

void prepareStroke(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume)
{
   if (!valid(layers, layers.active))
   {
      return;
   }
   SculptLayer& layer = layers.layers[static_cast<std::size_t>(layers.active)];
   if ((layer.strength != 1.0f) || !layer.visible)
   {
      layer.strength = 1.0f;
      layer.visible = true;
      refresh(layers, volume);
   }
}

void recordStroke(
   SculptLayers& layers,
   std::shared_ptr<const VoxelVolume>& volume,
   const VoxelVolume& before,
   std::shared_ptr<const VoxelVolume> after
)
{
   volume = after;
   if (!layers.base)
   {
      return;
   }
   // the volume the stroke started from, on the grid the stroke left: when the stroke grew the grid, the new part
   // continues the old field outward just as the stroke's own growing did
   const glm::ivec3 shift = brickShift(before, *after);
   const glm::ivec3 count = after->brickCount();
   std::shared_ptr<const VoxelVolume> start = std::make_shared<VoxelVolume>(before);
   if (count != before.brickCount())
   {
      start = sculpt::grownToCover(start, after->boxMin(), after->boxMax());
   }
   const bool start_fits = (start->brickCount() == count);
   if (count != before.brickCount())
   {
      // the base takes the grown part from the start (no layer changed it yet), every layer is empty there
      auto grown = std::make_shared<VoxelVolume>(*after);
      grown->revision = nextVoxelRevision();
      grown->inside = layers.base->inside;  // in object space, so it holds on the grown grid
      const glm::ivec3 old_count = layers.base->brickCount();
      for (std::size_t brick = 0; brick < grown->bricks.size(); ++brick)
      {
         const auto [first, last] = brickSamples(*after, brick);
         const glm::ivec3 old_brick = first / VoxelVolume::brick_size - shift;
         const bool old = glm::all(glm::greaterThanEqual(old_brick, glm::ivec3(0))) && glm::all(glm::lessThan(old_brick, old_count));
         if (old)
         {
            grown->bricks[brick] =
               layers.base->bricks[static_cast<std::size_t>(old_brick.x + old_count.x * (old_brick.y + old_count.y * old_brick.z))];
         }
         else
         {
            grown->bricks[brick] = start_fits ? start->bricks[brick] : after->bricks[brick];
         }
      }
      layers.base = std::move(grown);
      for (SculptLayer& layer : layers.layers)
      {
         layer.delta = layer.delta.shifted(shift, count);
      }
   }
   if (!start_fits)
   {
      return;
   }
   // only the bricks the stroke replaced changed
   std::shared_ptr<VoxelVolume> base;
   SparseGrid<float>* delta = valid(layers, layers.active) ? &layers.layers[static_cast<std::size_t>(layers.active)].delta : nullptr;
   for (std::size_t brick = 0; brick < after->bricks.size(); ++brick)
   {
      const auto& now = after->bricks[brick];
      const auto& was = start->bricks[brick];
      if (now == was)
      {
         continue;
      }
      if (delta != nullptr)
      {
         auto changed = delta->bricks[brick] ? std::make_shared<SparseGrid<float>::Brick>(*delta->bricks[brick])
                                             : std::make_shared<SparseGrid<float>::Brick>();
         if (!delta->bricks[brick])
         {
            changed->fill(0.0f);
         }
         for (std::size_t i = 0; i < changed->size(); ++i)
         {
            (*changed)[i] += (*now)[i] - (*was)[i];
         }
         delta->bricks[brick] = std::move(changed);
         continue;
      }
      if (!base)
      {
         base = std::make_shared<VoxelVolume>(*layers.base);
         base->revision = nextVoxelRevision();
      }
      auto changed = std::make_shared<VoxelVolume::Brick>(*base->bricks[brick]);
      for (std::size_t i = 0; i < changed->size(); ++i)
      {
         (*changed)[i] += (*now)[i] - (*was)[i];
      }
      const auto [first, last] = brickSamples(*base, brick);
      includeInside(*base, first, last, changed->data());
      base->bricks[brick] = std::move(changed);
   }
   if (base)
   {
      layers.base = std::move(base);
   }
}

void resample(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume, float cell_size)
{
   if (!layers.base)
   {
      volume = sculpt::resampled(*volume, cell_size);
      return;
   }
   // the base and the layers cover the same box, so they land on the same new grid
   const auto base = sculpt::resampled(*layers.base, cell_size);
   for (SculptLayer& layer : layers.layers)
   {
      layer.delta = deltaFrom(*sculpt::resampled(deltaVolume(layer.delta, *layers.base), cell_size));
   }
   layers.base = base;
   refresh(layers, volume);
}

VoxelVolume deltaVolume(const SparseGrid<float>& delta, const VoxelVolume& layout)
{
   VoxelVolume result;
   result.size = layout.size;
   result.origin = layout.origin;
   result.cell_size = layout.cell_size;
   result.revision = nextVoxelRevision();
   auto zero = std::make_shared<VoxelVolume::Brick>();
   zero->fill(0.0f);
   result.bricks.resize(layout.bricks.size(), zero);
   if (delta.matches(layout))
   {
      for (std::size_t brick = 0; brick < delta.bricks.size(); ++brick)
      {
         if (delta.bricks[brick])
         {
            result.bricks[brick] = delta.bricks[brick];
         }
      }
   }
   return result;
}

SparseGrid<float> deltaFrom(const VoxelVolume& volume)
{
   auto result = SparseGrid<float>::matching(volume);
   for (std::size_t brick = 0; brick < volume.bricks.size(); ++brick)
   {
      const auto& values = *volume.bricks[brick];
      const bool changed = std::any_of(values.begin(), values.end(), [](float value) { return std::abs(value) > unchanged_mm; });
      if (changed)
      {
         result.bricks[brick] = volume.bricks[brick];
      }
   }
   return result;
}
}  // namespace sculptlayers
