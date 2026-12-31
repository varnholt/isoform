#include "core/panelmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "core/partbodies.h"
#include "core/partbuilder.h"
#include "core/roundedbox.h"
#include "core/sectionmesh.h"

namespace
{
constexpr float quarter = 0.5f * std::numbers::pi_v<float>;

int quadsAlong(float length, float spacing)
{
   return std::max(1, static_cast<int>(std::lround(length / spacing)));
}

}  // namespace

std::optional<PolygonMesh> raisedPanelMesh(const PartValues& values, int wanted)
{
   const auto half = 0.5f * glm::vec2(values[0], values[1]);
   const float height = values[2];
   const float least = std::min(half.x, half.y);
   const float edge = std::clamp(values[5], 0.002f * least, std::min(0.4f * least, 0.9f * height));
   const bool angled = values[4] > 0.5f;
   const float corner = std::clamp(values[3], 1.2f * edge, 0.98f * least - (angled ? 0.4142136f * edge : 0.f));
   const auto straight = [&](float side) { return std::min(quadsAlong(side - corner, least), 12); };
   const RoundedBox box{half, corner, angled ? 1 : std::clamp(wanted / 8, 1, 6), {straight(half.x), straight(half.y)}, angled};
   PartBuilder builder(box.segments());
   const auto rim = box.ring(builder, 0.f, 0.f);
   box.cap(builder, rim, 0.f, 0.f, true);
   builder.start(rim);
   builder.to(box.ring(builder, 0.f, height - edge));
   builder.to(box.ring(builder, edge, height));
   box.cap(builder, builder.last(), edge, height, false);
   return builder.take();
}

std::optional<PolygonMesh> ventPlateMesh(const PartValues& values, int wanted)
{
   const auto half = 0.5f * glm::vec2(values[0], values[1]);
   const float border = std::min(values[5], 0.6f * std::min(half.x, half.y));
   const float corner = std::clamp(values[6], 0.05f * border, 0.5f * border);
   const float hole = std::min(clearanceRadius(values[7]), 0.3f * border);
   const auto field = half - border;
   const auto count = static_cast<int>(wholeNumber(values[3]));
   const float pitch = 2.f * field.y / static_cast<float>(count);
   const float slot = 0.5f * std::min(values[4], std::min(0.7f * pitch, field.x));
   const float end = field.x - std::min(0.5f * pitch - slot, 0.3f * field.x) - slot;

   const int fine = std::clamp((wanted + 8) / 16, 1, 2);  // quads on an eighth of a circle
   const int across = 2 * fine;                           // quads across the border
   const float spacing = std::max(border / static_cast<float>(across), 0.12f * field.x);
   // the quarter of a slot and the land round it, to the middle between two slots
   auto edge = lineOf({0.f, 0.5f * pitch}, {end, 0.5f * pitch}, quadsAlong(end, spacing));
   auto rim = lineOf({0.f, slot}, {end, slot}, static_cast<int>(edge.size()) - 1);
   append(edge, lineOf({end, 0.5f * pitch}, {field.x, 0.5f * pitch}, fine));
   const auto columns = edge;
   append(edge, lineOf({field.x, 0.5f * pitch}, {field.x, 0.f}, fine));
   append(rim, arcOf({end, 0.f}, slot, quarter, 0.f, 2 * fine));
   SectionMesh cell;
   cell.between(rim, edge);
   cell.mirrorY();
   SectionMesh section;
   SectionMesh::Points rows;
   for (int i = 0; i < count; ++i)
   {
      const float middle = pitch * (static_cast<float>(i) - 0.5f * static_cast<float>(count - 1));
      section.add(cell, {0.f, middle});
      append(rows, lineOf({field.x, middle - 0.5f * pitch}, {field.x, middle}, fine));
      append(rows, lineOf({field.x, middle}, {field.x, middle + 0.5f * pitch}, fine));
   }
   auto side = rows;
   std::ranges::for_each(side, [&](glm::vec2& point) { point.x = half.x; });
   section.between(rows, side, across);

   // the strip above the slots and the corner with its screw hole
   SectionMesh top;
   auto low = columns;
   auto high = columns;
   std::ranges::for_each(low, [&](glm::vec2& point) { point.y = field.y; });
   std::ranges::for_each(high, [&](glm::vec2& point) { point.y = half.y; });
   top.between(low, high, across);
   const auto centre = half - 0.5f * border;
   const auto bend = half - corner;
   auto outline = lineOf(field, {half.x, field.y}, across);
   append(outline, lineOf({half.x, field.y}, {half.x, bend.y}, fine));
   append(outline, arcOf(bend, corner, 0.f, quarter, 2 * fine));
   append(outline, lineOf({bend.x, half.y}, {field.x, half.y}, fine));
   append(outline, lineOf({field.x, half.y}, field, across));
   SectionMesh::Points round;
   for (size_t i = 0; i < outline.size(); ++i)
   {
      const float share = static_cast<float>(i) / static_cast<float>(outline.size() - 1);
      round.push_back(centre + hole * onCircle(-1.5f * quarter + 4.f * quarter * share));
   }
   top.between(outline, round, 2);
   top.mirrorY();
   section.add(top, {0.f, 0.f});
   section.mirrorX();
   return section.extruded(values[2], 1);
}

std::optional<PolygonMesh> accessHatchMesh(const PartValues& values, int wanted)
{
   const auto half = 0.5f * glm::vec2(values[0], values[1]);
   const float least = std::min(half.x, half.y);
   const float height = values[2];
   const float frame = std::min(values[3], 0.35f * least);
   const float gap = 0.15f * frame;
   const float edge = std::min(0.12f * height, 0.12f * frame);
   const float inset = frame + gap + edge;
   const float radius = std::clamp(values[4], 1.15f * inset, 0.9f * least);
   const float ground = 0.35f * height;
   const auto straight = glm::max(glm::ivec2(glm::round(2.f * (half - radius) / (0.3f * least))), 1);
   const RoundedBox box{half, radius, std::clamp(wanted / 12, 1, 4), straight};
   PartBuilder builder(box.segments());
   const auto first = box.ring(builder, 0.f, 0.f);
   box.cap(builder, first, 0.f, 0.f, true);
   builder.start(first);
   for (const auto& point : std::array<glm::vec2, 8>{
           {{0.f, height - edge},
            {edge, height},
            {frame - edge, height},
            {frame, height - edge},
            {frame, ground},
            {frame + gap, ground},
            {frame + gap, height - edge},
            {inset, height}}
        })
   {
      builder.to(box.ring(builder, point.x, point.y));
   }
   box.cap(builder, builder.last(), inset, height, false);

   const int segments = 12 * std::clamp((wanted + 12) / 24, 1, 2);
   if (values[5] > 0.5f)
   {
      const float head = 0.24f * frame;
      const float bevel = 0.3f * head;
      const auto diagonal = half - radius + (radius - 0.5f * frame) * std::numbers::sqrt2_v<float> / 2.f;
      const std::array<glm::vec2, 4> places{
         {diagonal, {0.f, half.y - 0.5f * frame}, {half.x - 0.5f * frame, 0.f}, {diagonal.x, -diagonal.y}}
      };
      for (const auto& place : places)
      {
         for (const float turn : {1.f, -1.f})
         {
            builder.append(roundBody(
               {{head, height - bevel}, {head, height + 0.6f * bevel}, {head - bevel, height + 1.6f * bevel}},
               segments,
               [&](const glm::vec3& point) { return point + glm::vec3(turn * place, 0.f); }
            ));
         }
      }
   }
   // two hinge barrels over the gap on the left
   const float barrel = 0.3f * frame;
   const float barrel_edge = 0.2f * barrel;
   const float barrel_half = 0.2f * (half.y - 0.5f * radius);
   for (const float side : {-1.f, 1.f})
   {
      const glm::vec3 middle(frame + 0.5f * gap - half.x, side * 0.5f * (half.y - 0.5f * radius), height);
      builder.append(roundBody(
         {{barrel - barrel_edge, -barrel_half},
          {barrel, barrel_edge - barrel_half},
          {barrel, barrel_half - barrel_edge},
          {barrel - barrel_edge, barrel_half}},
         segments,
         [&](const glm::vec3& point) { return middle + glm::vec3(point.y, point.z, point.x); }
      ));
   }
   // a turning latch on the right
   const float latch = std::min(0.7f * frame, 0.25f * (half.x - inset));
   const float latch_edge = 0.12f * latch;
   const float latch_top = height + 0.3f * latch;
   const glm::vec2 latch_middle(half.x - inset - 1.6f * latch, 0.f);
   builder.append(roundBody(
      {{latch, height - latch_edge}, {latch, latch_top - latch_edge}, {latch - latch_edge, latch_top}},
      2 * segments,
      [&](const glm::vec3& point) { return point + glm::vec3(latch_middle, 0.f); }
   ));
   const glm::vec2 grip(0.16f * latch, 0.72f * latch);
   SectionMesh bar;
   bar.between({-grip, {grip.x, -grip.y}}, {{-grip.x, grip.y}, grip}, 3);
   auto grip_mesh = bar.extruded(0.45f * latch, 1);
   for (auto& point : grip_mesh.positions)
   {
      point += glm::vec3(latch_middle, latch_top - 0.1f * latch);
   }
   builder.append(grip_mesh);
   return builder.take();
}
