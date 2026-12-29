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
   const auto& size = sizes[static_cast<size_t>(std::clamp(std::lround(values[0]), 0L, 2L))];
   const float a = size.half;
   const float inner = a - size.lip;
   const float wall = 0.106f * a;  // the web's half thickness, measured along x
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

std::optional<PolygonMesh> boxSectionMesh(const PartValues& values, int wanted)
{
   const auto half = 0.5f * glm::vec2(values[0], values[1]);
   const float least = std::min(half.x, half.y);
   const float wall = std::min(values[2], 0.6f * least);
   const float radius = std::clamp(values[3], 1.25f * wall, 0.9f * least);
   const auto straight = glm::max(glm::ivec2(glm::round(2.f * (half - radius) / (0.7f * least))), 1);
   const RoundedBox box{half, radius, std::clamp(wanted / 16, 1, 4), straight};
   PartBuilder builder(box.segments());
   const int rows = rowsAlong(values[4], 2.f * std::max(half.x, half.y));
   const auto level = [&](int row) { return values[4] * static_cast<float>(row) / static_cast<float>(rows); };
   const auto first = box.ring(builder, 0.f, 0.f);
   builder.start(first);
   for (int row = 1; row <= rows; ++row)
   {
      builder.to(box.ring(builder, 0.f, level(row)));
   }
   for (int row = rows; row >= 0; --row)
   {
      builder.to(box.ring(builder, wall, level(row)));
   }
   builder.to(first);
   return builder.take();
}

std::optional<PolygonMesh> gussetMesh(const PartValues& values, int wanted)
{
   const glm::vec2 leg(values[0], values[1]);
   const float least = std::min(leg.x, leg.y);
   const float end = std::clamp(values[3], 0.02f * least, 0.4f * least);
   const float notch = std::clamp(values[4], 0.02f * least, 0.3f * least);
   const float middle = 0.5f * (leg.x + leg.y - glm::length(leg));  // of the circle that touches all three sides
   const float hole = std::clamp(0.5f * values[5], 0.1f * middle, 0.6f * middle);
   const std::array<glm::vec2, 6> corners{{{notch, 0.f}, {leg.x, 0.f}, {leg.x, end}, {end, leg.y}, {0.f, leg.y}, {0.f, notch}}};
   const float spacing = 2.f * (leg.x + leg.y) / static_cast<float>(std::clamp(wanted, 16, 48));
   SectionMesh::Points outline;
   for (size_t i = 0; i < corners.size(); ++i)
   {
      const auto& next = corners[(i + 1) % corners.size()];
      const auto count = static_cast<int>(std::lround(glm::distance(corners[i], next) / spacing));
      append(outline, lineOf(corners[i], next, std::max(count, 1)));
   }
   // the hole's vertices lie towards those of the outline, but closer to evenly spread
   SectionMesh::Points rim;
   const glm::vec2 centre(middle);
   const auto direction = [&](size_t i)
   {
      const auto out = outline[i] - centre;
      return std::atan2(out.y, out.x);
   };
   const float first = direction(0);
   for (size_t i = 0; i < outline.size(); ++i)
   {
      const float even = 4.f * quarter * static_cast<float>(i) / static_cast<float>(outline.size() - 1);
      float turn = direction(i) - first;
      turn += (turn < -1e-4f) ? 4.f * quarter : 0.f;
      turn = (i + 1 == outline.size()) ? 4.f * quarter : turn;
      rim.push_back(centre + hole * onCircle(first + glm::mix(turn, even, 0.25f)));
   }
   SectionMesh section;
   section.between(outline, rim, 3);
   return section.extruded(values[2], 1);
}
