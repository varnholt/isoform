#include "core/beammesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "core/partbuilder.h"
#include "core/roundedbox.h"
#include "core/sectionmesh.h"

namespace
{
constexpr float quarter = 0.5f * std::numbers::pi_v<float>;

int rowsAlong(float length, float width)
{
   return std::clamp(static_cast<int>(std::lround(length / width)), 1, 40);
}
}  // namespace

std::optional<PolygonMesh> slotProfileMesh(const PartValues& values, int wanted)
{
   struct Size
   {
      float half;
      float slot;
      float lip;
      float cavity;
      float bore;
   };
   constexpr std::array<Size, 3> sizes{{{10.f, 3.1f, 1.8f, 5.7f, 2.1f}, {15.f, 4.1f, 2.2f, 8.25f, 3.4f}, {20.f, 4.1f, 4.5f, 10.f, 3.4f}}};
   auto size = sizes[static_cast<size_t>(std::clamp(std::lround(values[0]), 0L, 2L))];
   const float a = size.half;
   const float wall = 0.106f * a;  // the web's half thickness, measured along x
   size.slot = 0.5f * ownSize(values[2], 2.f * size.slot, 0.1f * a, 1.9f * size.cavity);
   size.lip = ownSize(values[3], size.lip, 0.14f * a, 0.95f * a - size.cavity - wall);
   size.bore = 0.5f * ownSize(values[4], 2.f * size.bore, 0.1f * a, 0.68f * a);
   const float inner = a - size.lip;
   const float core = 0.4f * a;
   const float corner = 0.15f * a;
   const int fine = (wanted >= 24) ? 2 : 1;
   // one eighth of the section, between x = 0 and the diagonal
   SectionMesh section;
   const float web = 0.5f * (2.f * core - wall);
   const float web_end = size.cavity + 0.5f * wall;
   auto foot = lineOf({0.f, core}, {core - wall, core}, fine);
   foot.emplace_back(web, web);
   section.between(foot, arcOf({0.f, 0.f}, size.bore, quarter, 0.5f * quarter, fine + 1));
   section.between({{core - wall, core}, {web, web}}, {{size.cavity, size.cavity + wall}, {web_end, web_end}}, 2);
   section.between({{size.cavity, size.cavity + wall}, {web_end, web_end}}, {{size.cavity, inner}, {inner, inner}});
   section.between({{size.slot, inner}, {size.cavity, inner}, {inner, inner}}, {{size.slot, a}, {size.cavity, a}, {a - corner, a}}, fine);
   section.mirrorDiagonal();
   const auto arc = arcOf(glm::vec2(a - corner), corner, quarter, 0.f, 2 * fine);
   if (fine == 1)
   {
      section.between({{inner, inner}, arc[0]}, {arc[2], arc[1]});
   }
   else
   {
      const glm::vec2 left = 0.5f * (glm::vec2(inner) + arc[0]);
      const glm::vec2 right(left.y, left.x);
      const auto middle = glm::vec2(0.5f * (left.x + 0.5f * (arc[1].x + arc[3].x)));
      section.between({glm::vec2(inner), left, arc[0]}, {right, middle, arc[1]});
      section.between({right, middle, arc[1]}, {arc[4], arc[3], arc[2]});
   }
   section.mirrorX();
   section.mirrorY();
   return section.extruded(values[1], rowsAlong(values[1], 2.f * a));
}

std::optional<PolygonMesh> beamMesh(const PartValues& values, int wanted)
{
   const float height = 0.5f * values[0];
   const float width = 0.5f * values[1];
   const float web = 0.5f * std::min(values[2], 0.8f * width);
   const float flange = std::min(values[3], 0.6f * height);
   const float inner = height - flange;
   const float root = std::clamp(values[4], 0.1f * web, 0.8f * std::min(width - web, inner));
   const int fine = std::clamp(wanted / 16, 1, 3);
   // one quarter of the section
   SectionMesh section;
   const float low = inner - root;
   section.between({{0.f, 0.f}, {web, 0.f}}, {{0.f, low}, {web, low}}, std::clamp(static_cast<int>(std::lround(low / (3.f * web))), 1, 6));
   auto outside = lineOf({0.f, low}, {0.f, height}, fine);
   append(outside, lineOf({0.f, height}, {web + root, height}, fine));
   section.between(arcOf({web + root, low}, root, 2.f * quarter, quarter, 2 * fine), outside);
   section.between({{web + root, inner}, {web + root, height}}, {{width, inner}, {width, height}}, 2);
   section.mirrorX();
   section.mirrorY();
   return section.extruded(values[5], rowsAlong(values[5], 0.5f * values[0]));
}
