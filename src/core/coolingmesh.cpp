#include "core/coolingmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/sectionmesh.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;

/// \brief the sides of evenly spaced blocks that fill a length from end to end, with rows of quads in between.
struct BlockLines
{
   std::vector<float> places;
   std::vector<bool> filled;  //!< whether the space after a line belongs to a block

   BlockLines(int blocks, float block, float pitch, int rows)
   {
      for (int i = 0; i < blocks; ++i)
      {
         const float middle = pitch * (static_cast<float>(i) - 0.5f * static_cast<float>(blocks - 1));
         for (int row = 0; row <= rows; ++row)
         {
            places.push_back(middle + block * (static_cast<float>(row) / static_cast<float>(rows) - 0.5f));
            filled.push_back(row < rows);
         }
      }
   }

   int spaces() const
   {
      return static_cast<int>(places.size()) - 1;
   }

   bool inBlock(int space) const
   {
      return (space >= 0) && (space < spaces()) && filled[static_cast<size_t>(space)];
   }
};

struct FanSize
{
   float width;
   float holes;  //!< distance of the screw holes
   float hole;   //!< diameter
};

constexpr std::array<FanSize, 6> fans{
   {{40.f, 32.f, 3.5f}, {60.f, 50.f, 4.3f}, {80.f, 71.5f, 4.3f}, {92.f, 82.5f, 4.3f}, {120.f, 105.f, 4.3f}, {140.f, 124.5f, 4.3f}}
};

/// \brief the chosen fan with the sizes the user set instead; the screw holes stay between the opening and the corners.
FanSize fanSize(const PartValues& values)
{
   const auto last = static_cast<int>(fans.size()) - 1;
   const auto& standard = fans[static_cast<size_t>(std::clamp(static_cast<int>(wholeNumber(values[0])), 0, last))];
   FanSize size{};
   size.width = ownSize(values[4], standard.width, 10.f, 300.f);
   const float half = 0.5f * size.width;
   size.hole = ownSize(values[6], standard.hole, 0.02f * half, 0.2f * half);
   const float hole = 0.5f * size.hole;
   const float nearest = 2.f * (0.71f * half + hole);
   size.holes = ownSize(values[5], standard.holes * size.width / standard.width, nearest, 2.f * (0.96f * half - hole));
   return size;
}

/// \brief a fan blade: a strip of a screw surface that also leans forward towards its tip.
struct Blade
{
   float inner;
   float outer;
   float hub;
   float low;
   float high;
   float thickness;
   float twist;  //!< angle per mm of height
   float lean;   //!< angle per mm of radius

   glm::vec3 at(float radius, float height, float side, float turn) const
   {
      const float slope = std::sqrt(1.2f + radius * radius * (twist * twist + lean * lean));
      const float middle = turn + twist * (height - 0.5f * (low + high)) + lean * (radius - hub);
      return {radius * onCircle(middle + side * 0.5f * thickness * slope / radius), height};
   }

   PolygonMesh mesh(float turn, int along, int rows) const
   {
      PartBuilder builder(2 * (along + 1));
      const auto ring = [&](float height)
      {
         // over the thickness at the tip, inwards on one side, over the thickness at the hub and out again
         return builder.placedRing(
            [&](int i)
            {
               const bool back = (i > 0) && (i <= along + 1);
               const int step = back ? i - 1 : ((i == 0) ? 0 : 2 * along + 2 - i);
               const float share = static_cast<float>(step) / static_cast<float>(along);
               return at(glm::mix(outer, inner, share), height, back ? 1.f : -1.f, turn);
            }
         );
      };
      builder.start(ring(low));
      builder.gridCap(builder.last(), 1, true);
      for (int row = 1; row <= rows; ++row)
      {
         builder.to(ring(glm::mix(low, high, static_cast<float>(row) / static_cast<float>(rows))));
      }
      builder.gridCap(builder.last(), 1, false);
      return builder.take();
   }
};
}  // namespace

std::optional<PolygonMesh> heatSinkMesh(const PartValues& values, int)
{
   const glm::vec2 size(values[0], values[1]);
   const float height = values[2];
   const float base = std::min(values[3], 0.8f * height);
   const int fins = static_cast<int>(wholeNumber(values[4]));
   const int blocks = static_cast<int>(wholeNumber(values[6])) + 1;
   const float fin = std::min(values[5], 0.7f * size.x / static_cast<float>(fins));
   const float pitch = (size.x - fin) / static_cast<float>(fins - 1);
   const float gap = (blocks > 1) ? std::min(pitch - fin, 0.5f * size.y / static_cast<float>(blocks)) : 0.f;
   const float block = (size.y - gap * static_cast<float>(blocks - 1)) / static_cast<float>(blocks);
   const BlockLines across(fins, fin, pitch, 1);
   const BlockLines along(blocks, block, block + gap, std::clamp(static_cast<int>(std::lround(block / (3.f * pitch))), 1, 8));

   // one grid of lines on three levels: under the base, on it and on top of the fins
   PartBuilder builder(4);
   const auto columns = static_cast<uint32_t>(across.places.size());
   const auto rows = static_cast<uint32_t>(along.places.size());
   for (const float z : {0.f, base, height})
   {
      for (const float y : along.places)
      {
         for (const float x : across.places)
         {
            builder.add({x, y, z});
         }
      }
   }
   const auto at = [&](int x, int y, uint32_t level)
   { return (level * rows + static_cast<uint32_t>(y)) * columns + static_cast<uint32_t>(x); };
   const auto isFin = [&](int x, int y) { return across.inBlock(x) && along.inBlock(y); };
   for (int y = 0; y < along.spaces(); ++y)
   {
      for (int x = 0; x < across.spaces(); ++x)
      {
         const uint32_t top = isFin(x, y) ? 2 : 1;
         builder.face(at(x, y, 0), at(x + 1, y, 0), at(x + 1, y + 1, 0), at(x, y + 1, 0), true);
         builder.face(at(x, y, top), at(x + 1, y, top), at(x + 1, y + 1, top), at(x, y + 1, top), false);
      }
   }
   const auto wall = [&](glm::ivec2 from, glm::ivec2 to, uint32_t level)
   { builder.face(at(from.x, from.y, level), at(to.x, to.y, level), at(to.x, to.y, level + 1), at(from.x, from.y, level + 1), false); };
   for (int x = 0; x < across.spaces(); ++x)
   {
      wall({x, 0}, {x + 1, 0}, 0);
      wall({x + 1, along.spaces()}, {x, along.spaces()}, 0);
   }
   for (int y = 0; y < along.spaces(); ++y)
   {
      wall({across.spaces(), y}, {across.spaces(), y + 1}, 0);
      wall({0, y + 1}, {0, y}, 0);
   }
   for (int y = 0; y < along.spaces(); ++y)
   {
      for (int x = 0; x < across.spaces(); ++x)
      {
         if (!isFin(x, y))
         {
            continue;
         }
         const std::array<glm::ivec2, 4> corners{{{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}}};
         const std::array<glm::ivec2, 4> beside{{{x, y - 1}, {x + 1, y}, {x, y + 1}, {x - 1, y}}};
         for (size_t side = 0; side < 4; ++side)
         {
            if (!isFin(beside[side].x, beside[side].y))
            {
               wall(corners[side], corners[(side + 1) % 4], 1);
            }
         }
      }
   }
   builder.dropUnused();
   return builder.take();
}

float fanRadius(const PartValues& values)
{
   return 0.5f * fanSize(values).width;
}

std::optional<PolygonMesh> coolingFanMesh(const PartValues& values, int wanted)
{
   const auto size = fanSize(values);
   const float half = 0.5f * size.width;
   const float thickness = values[1];
   const int blades = static_cast<int>(wholeNumber(values[2]));
   const bool frame = values[3] < 1.5f;
   const bool rotor = (values[3] < 0.5f) || !frame;
   const int segments = roundedTo(wanted, 24);
   const float opening = 0.955f * half;
   const float hub = 0.5f * ownSize(values[7], 0.8f * half, 0.4f * half, 1.5f * half);
   PartBuilder builder(segments);
   if (frame)
   {
      const HoledSquare plate{half, half - 0.5f * size.holes, opening, 0.5f * size.hole, 0.5f * size.holes};
      builder.append(plate.section(segments / 8).extruded(thickness, 2));
      builder.append(roundBody({{hub, 0.f}, {hub, 0.1f * thickness}}, segments, [](const glm::vec3& point) { return point; }));
      for (int i = 0; i < 4; ++i)
      {
         const float reach = 0.5f * (1.03f * opening - 0.8f * hub);
         auto strut = boxMesh({0.8f * hub + reach, 0.f, 0.05f * thickness}, {reach, 0.035f * half, 0.045f * thickness});
         const auto out = onCircle(tau * (0.125f + 0.25f * static_cast<float>(i)));
         std::ranges::for_each(
            strut.positions,
            [&](glm::vec3& point) { point = {point.x * out.x - point.y * out.y, point.x * out.y + point.y * out.x, point.z}; }
         );
         builder.append(strut);
      }
   }
   if (rotor)
   {
      const float low = 0.14f * thickness;
      const float high = 0.95f * thickness;
      const float edge = std::min(0.08f * hub, 0.2f * (high - low));
      builder.append(roundBody(
         {{hub, low}, {hub, high - edge}, {hub - edge, high}, {0.72f * hub, high}, {0.68f * hub, high - 0.4f * edge}},
         segments,
         [](const glm::vec3& point) { return point; }
      ));
      Blade blade{};
      blade.inner = 0.92f * hub;
      blade.outer = 0.97f * opening;
      blade.hub = hub;
      blade.low = 0.18f * thickness;
      blade.high = 0.88f * thickness;
      blade.thickness = 0.03f * half;
      const float tall = blade.high - blade.low;
      blade.twist = std::min(0.8f * tau / (static_cast<float>(blades) * tall), 4.f / blade.outer);
      blade.lean = 0.3f / (blade.outer - hub);
      for (int i = 0; i < blades; ++i)
      {
         const int along = std::clamp(segments / 12, 3, 8);
         builder.append(blade.mesh(tau * static_cast<float>(i) / static_cast<float>(blades), along, along));
      }
   }
   return builder.take();
}
