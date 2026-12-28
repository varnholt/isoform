#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

#include "asset/autounwrap.h"
#include "asset/uvpack.h"
#include "asset/uvrelax.h"
#include "check.h"

namespace
{
constexpr float radius = 10.0f;

/// a latitude/longitude ball around centre
void addBall(Mesh& mesh, const glm::vec3& centre, int rings, int segments)
{
   // one vertex at each pole, rings of segments between
   const auto first = static_cast<uint32_t>(mesh.positions.size());
   mesh.positions.push_back(centre - glm::vec3(0.0f, 0.0f, radius));
   for (int r = 1; r < rings; ++r)
   {
      const float polar = glm::pi<float>() * static_cast<float>(r) / static_cast<float>(rings);
      for (int s = 0; s < segments; ++s)
      {
         const float turn = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(segments);
         mesh.positions.push_back(
            centre + radius * glm::vec3(std::sin(polar) * std::cos(turn), std::sin(polar) * std::sin(turn), -std::cos(polar))
         );
      }
   }
   mesh.positions.push_back(centre + glm::vec3(0.0f, 0.0f, radius));
   const auto last = static_cast<uint32_t>(mesh.positions.size() - 1);
   const auto at = [&](int r, int s)
   { return (r == 0) ? first : ((r == rings) ? last : first + 1 + static_cast<uint32_t>((r - 1) * segments + (s % segments))); };
   for (int r = 0; r < rings; ++r)
   {
      for (int s = 0; s < segments; ++s)
      {
         if (r > 0)
         {
            mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r, s + 1), at(r + 1, s + 1)});
         }
         if (r + 1 < rings)
         {
            mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r + 1, s + 1), at(r + 1, s)});
         }
      }
   }
}

/// the coordinates a ball shape gives (ballSurfaceCoordinates in shaders/surface_coordinates.glsl)
SurfaceCoordinateSample ballSample(const glm::vec3& point, const glm::vec3& centre, int object)
{
   const glm::vec3 p = point - centre;
   const float polar = std::acos(std::clamp(-p.z / std::max(glm::length(p), 1e-6f), -1.0f, 1.0f));
   SurfaceCoordinateSample s;
   s.normal = glm::normalize(p);
   s.object_id = object;
   s.part = 0;
   const float around = std::atan2(-p.x, -p.y) / glm::two_pi<float>() + 0.5f;
   s.around = around - std::floor(around);
   s.along = polar * radius;
   s.ring = glm::two_pi<float>() * radius * std::sin(polar);
   s.part_length = glm::pi<float>() * radius;
   return s;
}

std::expected<AutoUnwrapResult, std::string> unwrapTwoBalls(bool share_mirrored)
{
   const glm::vec3 left(-20.0f, 0.0f, 0.0f);
   const glm::vec3 right(20.0f, 0.0f, 0.0f);
   Mesh mesh;
   addBall(mesh, left, 16, 24);
   addBall(mesh, right, 16, 24);
   const auto points = autoUnwrapSamplePoints(mesh);
   AutoUnwrapSurface surface;
   const std::size_t triangles = mesh.indices.size() / 3;
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      const bool is_left = points[i].x < 0.0f;
      (i < triangles ? surface.centres : surface.corners).push_back(ballSample(points[i], is_left ? left : right, is_left ? 1 : 2));
   }
   return autoUnwrap(mesh, surface, AutoUnwrapOptions{.pack = {.resolution = 256, .padding = 3}, .share_mirrored = share_mirrored});
}

/// the chart owning each texel once every chart's triangles are grown by the padding; -2 where two charts meet
std::vector<int> texelOwners(const AutoUnwrapResult& result, int size, int padding)
{
   std::vector<int> owner(static_cast<std::size_t>(size) * size, -1);
   const auto& mesh = result.mesh;
   for (std::size_t t = 0; (3 * t + 2) < mesh.indices.size(); ++t)
   {
      const glm::vec2 a = mesh.uvs[mesh.indices[3 * t]] * static_cast<float>(size);
      const glm::vec2 b = mesh.uvs[mesh.indices[3 * t + 1]] * static_cast<float>(size);
      const glm::vec2 c = mesh.uvs[mesh.indices[3 * t + 2]] * static_cast<float>(size);
      const glm::ivec2 low = glm::max(glm::ivec2(glm::floor(glm::min(a, glm::min(b, c)))) - padding, glm::ivec2(0));
      const glm::ivec2 high = glm::min(glm::ivec2(glm::floor(glm::max(a, glm::max(b, c)))) + padding, glm::ivec2(size - 1));
      const int chart = static_cast<int>(mesh.chart[t]);
      for (int y = low.y; y <= high.y; ++y)
      {
         for (int x = low.x; x <= high.x; ++x)
         {
            // a texel whose centre lies within the padding of the triangle (measured at its corners and edges' midpoints)
            const glm::vec2 p(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            bool near = false;
            for (const auto& q : {a, b, c, (a + b) * 0.5f, (b + c) * 0.5f, (c + a) * 0.5f, (a + b + c) / 3.0f})
            {
               near = near || (glm::length(p - q) <= static_cast<float>(padding));
            }
            if (!near)
            {
               continue;
            }
            auto& texel = owner[static_cast<std::size_t>(y) * size + x];
            texel = ((texel == -1) || (texel == chart)) ? chart : -2;
         }
      }
   }
   return owner;
}
}  // namespace

// Baked textures only work when no texel belongs to two places: charts grown by their padding never share a texel and
// stay inside the texture, and a ball opened along its seam lies flat without visible stretch and none of its
// triangles turned over.
TEST_CASE(auto_unwrap_charts_keep_apart_inside_the_texture)
{
   const auto result = unwrapTwoBalls(false);
   CHECK(result.has_value());
   if (!result)
   {
      return;
   }
   CHECK(result->charts.size() == 2);
   CHECK(result->fill > 0.3);
   for (const auto& uv : result->mesh.uvs)
   {
      CHECK((uv.x >= 0.0f) && (uv.x <= 1.0f) && (uv.y >= 0.0f) && (uv.y <= 1.0f));
   }
   // padding 3 on each chart: charts grown by their padding claim no texel twice
   const auto owners = texelOwners(*result, 256, 3);
   CHECK(std::ranges::count(owners, -2) == 0);
   for (const auto& chart : result->charts)
   {
      CHECK(chart.stretch < 1.2f);
      CHECK(chart.flipped_triangles == 0);
   }
}

// Mirrored twins can share texels when asked: then only one chart takes room in the texture.
TEST_CASE(auto_unwrap_mirrored_twins_share_texels_when_asked)
{
   const auto result = unwrapTwoBalls(true);
   CHECK(result.has_value());
   if (result)
   {
      CHECK(result->charts[0].shares_mirror != result->charts[1].shares_mirror);
   }
}

// Where the start is folded over (a part's coordinates reach over its neighbours, slivers in a crease) and relaxing
// does not unfold it, the result still has no triangle turned over, which would bake inside out. Here relaxing gets no
// iterations at all, so only the untangling can unfold the start.
TEST_CASE(relaxed_charts_have_no_triangle_turned_over)
{
   constexpr int size = 6;
   std::vector<glm::vec3> positions;
   std::vector<glm::vec2> uvs;
   for (int y = 0; y <= size; ++y)
   {
      for (int x = 0; x <= size; ++x)
      {
         positions.emplace_back(static_cast<float>(x), static_cast<float>(y), 0.0f);
         uvs.emplace_back(static_cast<float>(x), static_cast<float>(y));
      }
   }
   const auto at = [](int x, int y) { return static_cast<std::uint32_t>(y * (size + 1) + x); };
   std::vector<std::uint32_t> triangles;
   for (int y = 0; y < size; ++y)
   {
      for (int x = 0; x < size; ++x)
      {
         triangles.insert(triangles.end(), {at(x, y), at(x + 1, y), at(x + 1, y + 1), at(x, y), at(x + 1, y + 1), at(x, y + 1)});
      }
   }
   // two corners pushed across their neighbours, one of them on the edge
   uvs[at(3, 3)] = glm::vec2(4.6f, 2.4f);
   uvs[at(0, 2)] = glm::vec2(1.7f, 2.2f);
   relaxAsRigidAsPossible(positions, triangles, uvs, 0);
   int turned_over = 0;
   for (std::size_t t = 0; (3 * t) < triangles.size(); ++t)
   {
      const glm::vec2 a = uvs[triangles[3 * t]], b = uvs[triangles[3 * t + 1]], c = uvs[triangles[3 * t + 2]];
      turned_over += (((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) <= 0.0f) ? 1 : 0;
   }
   CHECK(turned_over == 0);
}

TEST_CASE(relaxing_survives_a_corner_of_only_flat_triangles)
{
   // a square laid out mirrored, plus a corner on its diagonal that only touches a triangle without area: that corner
   // must not stop the whole chart from relaxing out of its mirrored start
   const std::vector<glm::vec3> positions{{0.5f, 0.5f, 0}, {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
   const std::vector<std::uint32_t> triangles{1, 3, 0, 1, 2, 3, 1, 3, 4};
   std::vector<glm::vec2> uvs;
   for (const auto& p : positions)
   {
      uvs.emplace_back(-p.x, p.y);
   }
   relaxAsRigidAsPossible(positions, triangles, uvs, 10);
   for (std::size_t t = 1; t < 3; ++t)
   {
      const glm::vec2 a = uvs[triangles[3 * t]], b = uvs[triangles[3 * t + 1]], c = uvs[triangles[3 * t + 2]];
      CHECK(((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) > 0.0f);
   }
}

TEST_CASE(flat_chart_packs_into_the_texture)
{
   // three points on a line: a chart with a length but no area
   std::vector<glm::vec2> uvs{{0.0f, 0.0f}, {10.0f, 0.0f}, {20.0f, 0.0f}};
   const auto packing = packCharts(uvs, {0, 0, 0}, 1, {0, 1, 2}, UvPackOptions{.resolution = 256, .padding = 2});
   CHECK(packing.has_value());
   for (const auto& uv : uvs)
   {
      CHECK((uv.x >= 0.0f) && (uv.x <= 1.0f) && (uv.y >= 0.0f) && (uv.y <= 1.0f));
   }
}

// A small round part whose shape gives no surface coordinates (a revolved stick beside a big shell) is cut by the
// directions it faces. Its pieces are too small to stand alone, but joining them all into one chart and projecting it
// flat folds the ball onto itself: its texture would show mirrored and smeared (#337). Every triangle must lie the
// right way round, none on another, and the layout must report nothing that would spoil the bake.
TEST_CASE(auto_unwrap_small_round_part_without_coordinates_does_not_fold)
{
   Mesh mesh;
   constexpr float half = 100.0f;
   for (int corner = 0; corner < 8; ++corner)
   {
      mesh.positions.emplace_back((corner & 1) ? half : -half, (corner & 2) ? half : -half, ((corner & 4) ? half : -half) - 2 * half);
   }
   // each side of the box as two triangles, facing out
   mesh.indices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5};
   const auto box_triangles = mesh.indices.size() / 3;
   addBall(mesh, glm::vec3(0.0f, 0.0f, radius), 12, 16);
   const auto points = autoUnwrapSamplePoints(mesh);
   AutoUnwrapSurface surface;
   const std::size_t triangles = mesh.indices.size() / 3;
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      const std::size_t t = (i < triangles) ? i : (i - triangles) / 3;
      SurfaceCoordinateSample s;
      s.object_id = (t < box_triangles) ? 1 : 2;
      (i < triangles ? surface.centres : surface.corners).push_back(s);
   }
   const auto result = autoUnwrap(mesh, surface, AutoUnwrapOptions{.pack = {.resolution = 512, .padding = 2}});
   CHECK(result.has_value());
   if (result)
   {
      CHECK(result->mirrored_triangles == 0);
      CHECK(result->overlapping_triangles == 0);
      CHECK(autoUnwrapProblems(*result).empty());
   }
}
