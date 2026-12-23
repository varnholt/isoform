#include "core/sculptpaint.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <utility>

namespace sculptpaint
{
namespace
{
constexpr int brick = VoxelVolume::brick_size;
constexpr float full = 255.0f;

std::uint8_t toByte(float value)
{
   return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * full));
}

float fromByte(std::uint32_t value, int shift)
{
   return static_cast<float>((value >> shift) & 0xffu) / full;
}

/// \brief how much of a change goes through at a sample: 1 where nothing is masked.
float freedom(const sculptmask::Mask& mask, const glm::ivec3& sample)
{
   return 1.0f - static_cast<float>(mask.at(sample)) / full;
}

/// \brief paints one dab without mirroring.
void paintDab(
   Paint& paint,
   const VoxelVolume& volume,
   const sculpt::BrushSettings& settings,
   const glm::vec3& center,
   const glm::vec3& new_color,
   const sculptmask::Mask& mask
)
{
   const float radius = std::max(settings.radius_mm, 1e-3f);
   const float cell = volume.cell_size;
   const glm::ivec3 lo = glm::max(glm::ivec3(glm::floor((center - radius - volume.origin) / cell)), glm::ivec3(0));
   const glm::ivec3 hi = glm::min(glm::ivec3(glm::ceil((center + radius - volume.origin) / cell)), volume.size - 1);
   if (glm::any(glm::greaterThan(lo, hi)))
   {
      return;
   }
   const float strength = std::clamp(settings.strength, 0.0f, 1.0f);
   const glm::ivec3 count = volume.brickCount();
   const glm::ivec3 first = lo / brick;
   const glm::ivec3 last = hi / brick;
   for (int bz = first.z; bz <= last.z; ++bz)
   {
      for (int by = first.y; by <= last.y; ++by)
      {
         for (int bx = first.x; bx <= last.x; ++bx)
         {
            const auto index = static_cast<std::size_t>(bx + count.x * (by + count.y * bz));
            auto data = paint.bricks[index] ? std::make_shared<Paint::Brick>(*paint.bricks[index]) : std::make_shared<Paint::Brick>();
            if (!paint.bricks[index])
            {
               data->fill(0u);
            }
            bool any = false;
            const glm::ivec3 base = glm::ivec3(bx, by, bz) * brick;
            for (int z = 0; z < brick; ++z)
            {
               for (int y = 0; y < brick; ++y)
               {
                  for (int x = 0; x < brick; ++x)
                  {
                     const glm::ivec3 sample = base + glm::ivec3(x, y, z);
                     const glm::vec3 point = volume.origin + glm::vec3(sample) * cell;
                     float weight = sculpt::falloffWeight(settings.falloff, glm::length(point - center) / radius);
                     std::uint32_t& value = (*data)[static_cast<std::size_t>(x + brick * (y + brick * z))];
                     if (weight > 0.0f)
                     {
                        weight *= strength * freedom(mask, sample);
                        const float before = cover(value);
                        if (settings.invert)
                        {
                           value = pack(color(value), before * (1.0f - weight));
                        }
                        else
                        {
                           // an unpainted sample takes the new colour as it is, a painted one blends towards it
                           const glm::vec3 blended = (before > 0.0f) ? glm::mix(color(value), new_color, weight) : new_color;
                           value = pack(blended, before + (1.0f - before) * weight);
                        }
                     }
                     any = any || (cover(value) > 0.0f);
                  }
               }
            }
            paint.bricks[index] = any ? std::move(data) : nullptr;
         }
      }
   }
}
}  // namespace

std::uint32_t pack(const glm::vec3& value, float amount)
{
   if (toByte(amount) == 0)
   {
      return 0u;  // unpainted samples are all zero, so an emptied brick can be dropped
   }
   return static_cast<std::uint32_t>(toByte(value.r)) | (static_cast<std::uint32_t>(toByte(value.g)) << 8) |
          (static_cast<std::uint32_t>(toByte(value.b)) << 16) | (static_cast<std::uint32_t>(toByte(amount)) << 24);
}

glm::vec3 color(std::uint32_t value)
{
   return {fromByte(value, 0), fromByte(value, 8), fromByte(value, 16)};
}

float cover(std::uint32_t value)
{
   return fromByte(value, 24);
}

Paint painted(
   const Paint& paint,
   const VoxelVolume& volume,
   const sculpt::BrushSettings& settings,
   const glm::vec3& center,
   const glm::vec3& new_color,
   const sculptmask::Mask& mask
)
{
   Paint result = paint.matches(volume) ? paint : Paint::matching(volume);
   for (const glm::vec3& mirror : sculpt::mirrorFactors(settings.symmetry))
   {
      paintDab(result, volume, settings, center * mirror, new_color, mask);
   }
   return result;
}

PaintStroke::PaintStroke(std::shared_ptr<const VoxelVolume> volume, const sculpt::BrushSettings& settings, const glm::vec3& color)
    : _volume(std::move(volume)), _settings(settings), _color(color), _path(sculpt::dabSpacing(settings))
{
}

void PaintStroke::moveTo(Paint& paint, const glm::vec3& point, const sculptmask::Mask& mask)
{
   for (const glm::vec3& dab : _path.moveTo(point))
   {
      paint = painted(paint, *_volume, _settings, dab, _color, mask);
   }
}

Paint filled(const Paint& paint, const VoxelVolume& volume, const glm::vec3& new_color, const sculptmask::Mask& mask)
{
   const bool has_paint = paint.matches(volume);
   Paint result = Paint::matching(volume);
   const glm::ivec3 count = volume.brickCount();
   for (std::size_t index = 0; index < result.bricks.size(); ++index)
   {
      if (!sculptmask::nearSurface(volume, index))
      {
         result.bricks[index] = has_paint ? paint.bricks[index] : nullptr;
         continue;
      }
      auto data = std::make_shared<Paint::Brick>();
      const auto b = static_cast<int>(index);
      const glm::ivec3 base = glm::ivec3(b % count.x, (b / count.x) % count.y, b / (count.x * count.y)) * brick;
      for (int z = 0; z < brick; ++z)
      {
         for (int y = 0; y < brick; ++y)
         {
            for (int x = 0; x < brick; ++x)
            {
               const glm::ivec3 sample = base + glm::ivec3(x, y, z);
               const std::uint32_t before = has_paint ? paint.at(sample) : 0u;
               const float free = freedom(mask, sample);
               const float amount = cover(before) + (1.0f - cover(before)) * free;
               const glm::vec3 blended = (cover(before) > 0.0f) ? glm::mix(color(before), new_color, free) : new_color;
               (*data)[static_cast<std::size_t>(x + brick * (y + brick * z))] = pack(blended, amount);
            }
         }
      }
      result.bricks[index] = std::move(data);
   }
   return result;
}

sculptmask::Mask channel(const Paint& paint, int index)
{
   sculptmask::Mask result;
   result.brick_count = paint.brick_count;
   result.bricks.resize(paint.bricks.size());
   const int shift = index * 8;
   for (std::size_t b = 0; b < paint.bricks.size(); ++b)
   {
      if (const auto& data = paint.bricks[b])
      {
         auto values = std::make_shared<sculptmask::Mask::Brick>();
         for (std::size_t i = 0; i < values->size(); ++i)
         {
            (*values)[i] = static_cast<std::uint8_t>(((*data)[i] >> shift) & 0xffu);
         }
         result.bricks[b] = std::move(values);
      }
   }
   return result;
}

Paint fromChannels(const sculptmask::Mask& red, const sculptmask::Mask& green, const sculptmask::Mask& blue, const sculptmask::Mask& amount)
{
   Paint result;
   result.brick_count = amount.brick_count;
   result.bricks.resize(amount.bricks.size());
   const auto byte = [](const sculptmask::Mask& grid, std::size_t b, std::size_t i) -> std::uint32_t
   { return ((b < grid.bricks.size()) && grid.bricks[b]) ? (*grid.bricks[b])[i] : 0u; };
   for (std::size_t b = 0; b < amount.bricks.size(); ++b)
   {
      if (!amount.bricks[b])
      {
         continue;
      }
      auto values = std::make_shared<Paint::Brick>();
      for (std::size_t i = 0; i < values->size(); ++i)
      {
         const std::uint32_t a = byte(amount, b, i);
         (*values)[i] = (a == 0) ? 0u : (byte(red, b, i) | (byte(green, b, i) << 8) | (byte(blue, b, i) << 16) | (a << 24));
      }
      result.bricks[b] = std::move(values);
   }
   return result;
}
}  // namespace sculptpaint
