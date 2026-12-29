#include "core/structuremesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/trigonometric.hpp>

#include "core/metricsizes.h"
#include "core/partbuilder.h"
#include "core/sheetmesh.h"

namespace
{
using Values = std::vector<float>;

float clearanceRadius(float choice)
{
   return 0.5f * metricSize(choice).hole_medium;
}

float wholeNumber(float value)
{
   return std::floor(value + 0.5f);
}

/// \brief evenly spaced places round `middle`.
std::vector<float> row(float middle, float count, float pitch)
{
   std::vector<float> places;
   for (float i = 0.f; i < count; ++i)
   {
      places.push_back(middle + pitch * (i - 0.5f * (count - 1.f)));
   }
   return places;
}

/// \brief builds a sheet bent along a path in the plane y = 0; the path is the middle of its thickness.
std::optional<PolygonMesh> bentSheet(Sheet sheet, const SheetPath& path, int wanted)
{
   sheet.end = path.length();
   sheet.bends = path.bends();
   return sheetMesh(
      sheet,
      wanted,
      [&](const glm::vec3& flat)
      {
         const auto point = path.at(flat.x, flat.z - 0.5f * sheet.thickness);
         return glm::vec3(point.x, flat.y, point.y);
      }
   );
}

PolygonMesh turnedAlongY(const std::vector<glm::vec2>& outline, bool closed, float height, int segments)
{
   PartBuilder builder(segments);
   if (closed)
   {
      builder.loop(outline);
   }
   else
   {
      const auto first = builder.ring(outline.front().x, outline.front().y);
      builder.roundCap(first, outline.front().x, true);
      builder.start(first);
      builder.along(outline);
      builder.roundCap(builder.last(), outline.back().x, false);
   }
   for (auto& point : builder.positions())
   {
      point = {point.y, point.z, point.x + height};
   }
   return builder.take();
}
}  // namespace

std::optional<PolygonMesh> mountingPlateMesh(const Values& values, int wanted)
{
   const glm::vec2 size(values[0], values[1]);
   const glm::vec2 count(wholeNumber(values[4]), wholeNumber(values[5]));
   const float edge = std::min(values[6], 0.4f * std::min(size.x, size.y));
   const auto pitch = (size - 2.f * edge) / glm::max(count - 1.f, glm::vec2(1.f));
   const float room = std::min(edge, 0.5f * std::min((count.x > 1.5f) ? pitch.x : size.x, (count.y > 1.5f) ? pitch.y : size.y));
   Sheet sheet;
   sheet.begin = -0.5f * size.x;
   sheet.end = 0.5f * size.x;
   sheet.half_width = 0.5f * size.y;
   sheet.thickness = values[2];
   sheet.along = row(0.f, count.x, pitch.x);
   sheet.across = row(0.f, count.y, pitch.y);
   sheet.hole = std::min(clearanceRadius(values[7]), 0.45f * room);
   if (values[8] > 0.5f)
   {
      sheet.head = std::min(std::min(metricSize(values[7]).diameter, 0.75f * room), sheet.hole + 0.8f * sheet.thickness);
   }
   const float beside = edge - std::max(sheet.hole, sheet.head);
   sheet.begin_corner = sheet.end_corner = std::min(values[3], std::min(0.9f * edge, 2.f * beside));
   return sheetMesh(sheet, wanted, [](const glm::vec3& flat) { return flat; });
}

std::optional<PolygonMesh> angleBracketMesh(const Values& values, int wanted)
{
   const float base = values[0];
   const float upright = values[1];
   const float t = std::min(values[3], 0.12f * std::min(base, upright));
   const float count = wholeNumber(values[4]);
   const float pitch = values[2] / count;
   const float room = 0.5f * std::min(pitch, std::min(base, upright) - 2.f * t);
   SheetPath path({0.5f * t, upright}, {0.f, -1.f});
   path.straight(upright - 2.f * t).turn(1.5f * t, 1.f).straight(base - 2.f * t);
   Sheet sheet;
   sheet.half_width = 0.5f * values[2];
   sheet.thickness = t;
   sheet.begin_corner = sheet.end_corner = 0.5f * room;
   sheet.along = {0.5f * upright - t, path.length() - 0.5f * base + t};
   sheet.across = row(0.f, count, pitch);
   sheet.hole = std::min(clearanceRadius(values[5]), 0.6f * room);
   return bentSheet(sheet, path, wanted);
}

std::optional<PolygonMesh> channelBracketMesh(const Values& values, int wanted)
{
   const float base = values[0];
   const float upright = values[1];
   const float t = std::min(values[3], 0.12f * std::min(0.5f * base, upright));
   const float columns = wholeNumber(values[4]);
   const float count = wholeNumber(values[5]);
   const float pitch = values[2] / count;
   const float base_pitch = (base - 4.f * t) / columns;
   const float room = 0.5f * std::min(std::min(pitch, base_pitch), upright - 2.f * t);
   SheetPath path({0.5f * (t - base), upright}, {0.f, -1.f});
   path.straight(upright - 2.f * t).turn(1.5f * t, 1.f).straight(base - 4.f * t).turn(1.5f * t, 1.f).straight(upright - 2.f * t);
   Sheet sheet;
   sheet.half_width = 0.5f * values[2];
   sheet.thickness = t;
   sheet.begin_corner = sheet.end_corner = 0.5f * room;
   sheet.along = row(0.5f * path.length(), columns, base_pitch);
   sheet.along.insert(sheet.along.begin(), 0.5f * upright - t);
   sheet.along.push_back(path.length() - 0.5f * upright + t);
   sheet.across = row(0.f, count, pitch);
   sheet.hole = std::min(clearanceRadius(values[6]), 0.6f * room);
   return bentSheet(sheet, path, wanted);
}

std::optional<PolygonMesh> pipeClampMesh(const Values& values, int wanted)
{
   const float inner = 0.5f * values[0];
   const float t = std::min(values[2], 0.4f * inner);
   const float hole = std::min(clearanceRadius(values[3]), 0.3f * values[1]);
   const float foot = 5.f * hole;
   SheetPath path({-inner - 2.f * t - foot, 0.5f * t}, {1.f, 0.f});
   path.straight(foot).turn(1.5f * t, 1.f).straight(inner - 2.f * t).turn(-inner - 0.5f * t, 2.f);
   path.straight(inner - 2.f * t).turn(1.5f * t, 1.f).straight(foot);
   Sheet sheet;
   sheet.half_width = 0.5f * values[1];
   sheet.thickness = t;
   sheet.begin_corner = sheet.end_corner = std::min(1.5f * hole, 0.8f * sheet.half_width);
   sheet.along = {0.5f * foot, path.length() - 0.5f * foot};
   sheet.across = {0.f};
   sheet.hole = hole;
   return bentSheet(sheet, path, wanted);
}

std::optional<PolygonMesh> hingeMesh(const Values& values, int wanted)
{
   const float height = values[0];
   const float leaf = values[1];
   const float t = std::min(values[2], 0.12f * leaf);
   const float gap = std::min(values[7], 0.25f * t);
   const float bore = 0.8f * t + gap;
   const float barrel = bore + t;
   const int count = 3 + 2 * static_cast<int>(wholeNumber(values[4]));
   const float knuckle = height / static_cast<float>(count);
   const float start = barrel + gap;
   const float holes = wholeNumber(values[5]);
   const float pitch = height / holes;
   const float room = 0.5f * std::min(pitch, leaf - start);
   Sheet sheet;
   sheet.begin = start;
   sheet.end = leaf;
   sheet.half_width = 0.5f * height;
   sheet.thickness = t;
   sheet.end_corner = 0.5f * room;
   sheet.along = {0.5f * (start + leaf)};
   sheet.across = row(0.f, holes, pitch);
   sheet.hole = std::min(clearanceRadius(values[6]), 0.45f * room);
   sheet.head = std::min(std::min(metricSize(values[6]).diameter, 0.75f * room), sheet.hole + 0.8f * t);
   const float angle = glm::radians(values[3]);
   const int segments = 12 * std::max(1, (wanted + 6) / 12);
   PartBuilder builder(segments);
   for (const bool moving : {false, true})
   {
      if (values[8] > 0.5f && (moving != (values[8] > 1.5f)))
      {
         continue;
      }
      const auto place = [&](const glm::vec3& flat)
      {
         const float z = flat.z - barrel;
         return moving ? glm::vec3(
                            flat.x * std::cos(angle) + z * std::sin(angle), flat.y, flat.x * std::sin(angle) - z * std::cos(angle) + barrel
                         )
                       : flat;
      };
      const auto plate = sheetMesh(sheet, wanted, place, moving);
      if (!plate)
      {
         return std::nullopt;
      }
      builder.append(*plate);
      for (int i = moving ? 1 : 0; i < count; i += 2)
      {
         const float middle = knuckle * (static_cast<float>(i) - 0.5f * static_cast<float>(count - 1));
         const float half = 0.5f * (knuckle - gap);
         builder.append(turnedAlongY(
            {{bore, middle - half}, {barrel, middle - half}, {barrel, middle + half}, {bore, middle + half}}, true, barrel, segments
         ));
         // the tab that joins the knuckle to the leaf, under the barrel
         PartBuilder tab(4);
         const auto ring = [&](float z)
         {
            return tab.placedRing(
               [&](int corner)
               {
                  const bool far = (corner == 0) || (corner == 3);
                  const auto point = place({far ? start : 0.f, middle + ((corner > 1) ? -half : half), z});
                  return point;
               }
            );
         };
         tab.start(ring(0.f));
         tab.gridCap(tab.last(), 1, true);
         tab.to(ring(t));
         tab.gridCap(tab.last(), 1, false);
         auto mesh = tab.take();
         for (auto& face : mesh.faces)
         {
            if (moving)
            {
               std::swap(face.corners[1], face.corners[3]);
            }
         }
         builder.append(mesh);
      }
   }
   if (values[8] < 1.5f)
   {
      const float radius = 0.8f * t;
      const float edge = 0.2f * t;
      const float half = 0.5f * height + 0.4f * t;
      builder.append(turnedAlongY(
         {{radius - edge, -half}, {radius, edge - half}, {radius, half - edge}, {radius - edge, half}}, false, barrel, segments
      ));
   }
   return builder.take();
}

std::optional<PolygonMesh> pullHandleMesh(const Values& values, int wanted)
{
   const float spacing = values[0];
   const float r = 0.5f * std::min(values[2], 0.4f * std::min(values[1], spacing));
   const float top = values[1] - r;
   const float bend = std::min(3.f * r, 0.45f * std::min(top, spacing));
   const float straight = top - bend;
   const float hole = std::min(0.42f * metricSize(values[4]).diameter, 0.6f * r);
   const float depth = std::min(5.f * hole, 0.8f * straight);
   const float wide = std::max(0.5f * values[3], 1.15f * r);
   const float low = std::min(0.7f * r, 0.6f * straight);
   const float edge = 0.15f * low;
   SheetPath path({-0.5f * spacing, 0.f}, {0.f, 1.f});
   path.straight(straight).turn(-bend, 1.f).straight(spacing - 2.f * bend).turn(-bend, 1.f).straight(straight);
   // built as a straight bar along z, then laid along the path
   const float length = path.length();
   const int segments = 12 * std::max(1, (wanted + 6) / 12);
   const int steps = std::max(3, segments / 6);
   PartBuilder builder(segments);
   const auto end = builder.ring(hole, depth);
   builder.roundCap(end, hole, true);
   builder.start(end);
   builder.along({{hole, 0.f}, {wide - edge, 0.f}, {wide, edge}, {wide, low - edge}, {wide - edge, low}, {r, low}});
   for (const auto& turn : path.bends())
   {
      for (int i = 0; i <= steps; ++i)
      {
         builder.to(builder.ring(r, glm::mix(turn.from, turn.to, static_cast<float>(i) / static_cast<float>(steps))));
      }
   }
   builder.along(
      {{r, length - low},
       {wide - edge, length - low},
       {wide, length - low + edge},
       {wide, length - edge},
       {wide - edge, length},
       {hole, length},
       {hole, length - depth}}
   );
   builder.roundCap(builder.last(), hole, false);
   for (auto& point : builder.positions())
   {
      const auto side = path.at(point.z, -point.x);
      point = {side.x, point.y, side.y};
   }
   return builder.take();
}
