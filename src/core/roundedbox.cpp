#include "core/roundedbox.h"

#include <array>
#include <numbers>

#include "core/partvalues.h"

namespace
{
constexpr std::array<glm::vec2, 4> corner_signs{{{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}};
}

Ring RoundedBox::ring(PartBuilder& builder, float inset, float z) const
{
   constexpr float quarter = 0.5f * std::numbers::pi_v<float>;
   Ring result;
   const auto onCorner = [&](size_t side, float share)
   {
      // share runs from -1 to 1 over a corner; the first corner faces the lower left
      if (angled)
      {
         const float cut = cutAt(inset);
         const auto from = onCircle(quarter * (static_cast<float>(side) + 2.f));
         const auto to = onCircle(quarter * (static_cast<float>(side) + 3.f));
         return corner_signs[side] * (half - inset - cut) + cut * glm::mix(from, to, 0.5f + 0.5f * share);
      }
      const float angle = quarter * (static_cast<float>(side) + 2.5f + 0.5f * share);
      return corner_signs[side] * (half - radius) + (radius - inset) * onCircle(angle);
   };
   const auto steps = static_cast<float>(corner);
   for (size_t side = 0; side < 4; ++side)
   {
      const size_t next = (side + 1) % 4;
      const int count = (side % 2 == 0) ? straight.x : straight.y;
      for (int i = 0; i < corner; ++i)
      {
         result.push_back(builder.add({onCorner(side, static_cast<float>(i) / steps), z}));
      }
      for (int i = 0; i < count; ++i)
      {
         const auto share = static_cast<float>(i) / static_cast<float>(count);
         result.push_back(builder.add({glm::mix(onCorner(side, 1.f), onCorner(next, -1.f), share), z}));
      }
      for (int i = 0; i < corner; ++i)
      {
         result.push_back(builder.add({onCorner(next, static_cast<float>(i) / steps - 1.f), z}));
      }
   }
   return result;
}

void RoundedBox::cap(PartBuilder& builder, const Ring& rim, float inset, float z, bool bottom) const
{
   // a rectangle inside the rounded corners first, so the grid's own corners are square
   const auto square = half - inset - (angled ? 0.8f * cutAt(inset) : 0.5f * (radius - inset));
   Ring inner;
   for (size_t side = 0; side < 4; ++side)
   {
      const int count = 2 * corner + ((side % 2 == 0) ? straight.x : straight.y);
      for (int i = 0; i < count; ++i)
      {
         const auto share = static_cast<float>(i) / static_cast<float>(count);
         inner.push_back(builder.add({glm::mix(corner_signs[side], corner_signs[(side + 1) % 4], share) * square, z}));
      }
   }
   builder.setSegments(segments());
   builder.gridCap(inner, 2 * corner + straight.x, bottom);
   if (bottom)
   {
      builder.join(inner, rim);
   }
   else
   {
      builder.join(rim, inner);
   }
}
