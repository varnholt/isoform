#include "asset/uvlayoutimage.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <map>
#include <vector>

namespace
{
const glm::vec3 background(0.11f, 0.12f, 0.14f);
const glm::vec3 edge_color(0.05f, 0.05f, 0.06f);
// log2 of the scale change that shows full red (half size) or blue (double size), as CHECK_STRETCH_RED in
// shaders/viewport.glsl
constexpr float full_stretch = 1.0f;
// how far (pixels) beside an edge's middle the image is looked at to tell an outline from a closed cut
constexpr float outline_probe = 1.5f;

/// the heat maps' ramp (heatColor() in shaders/viewport.glsl): blue at 0 over green and yellow to red at 1
glm::vec3 heat(float x)
{
   return glm::clamp(
      glm::vec3(1.5f - std::abs(4.0f * x - 3.0f), 1.5f - std::abs(4.0f * x - 2.0f), 1.5f - std::abs(4.0f * x - 1.0f)), 0.0f, 1.0f
   );
}

void put(BakedImage& image, int x, int y, const glm::vec3& color)
{
   if ((x < 0) || (y < 0) || (x >= image.size) || (y >= image.size))
   {
      return;
   }
   // rows from the top: v = 1 is row 0
   auto* texel = &image.rgba[4 * (static_cast<std::size_t>(image.size - 1 - y) * image.size + x)];
   for (int i = 0; i < 3; ++i)
   {
      texel[i] = static_cast<std::uint8_t>(std::lround(255.0f * std::clamp(color[i], 0.0f, 1.0f)));
   }
   texel[3] = 255;
}

float cross(const glm::vec2& a, const glm::vec2& b, const glm::vec2& p)
{
   return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

void fillTriangle(
   BakedImage& image,
   std::vector<bool>& covered,
   const glm::vec2& a,
   const glm::vec2& b,
   const glm::vec2& c,
   const glm::vec3& color
)
{
   const glm::ivec2 low = glm::max(glm::ivec2(glm::floor(glm::min(a, glm::min(b, c)))), glm::ivec2(0));
   const glm::ivec2 high = glm::min(glm::ivec2(glm::ceil(glm::max(a, glm::max(b, c)))), glm::ivec2(image.size - 1));
   const float area = cross(a, b, c);
   if (area == 0.0f)
   {
      return;
   }
   for (int y = low.y; y <= high.y; ++y)
   {
      for (int x = low.x; x <= high.x; ++x)
      {
         const glm::vec2 p(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
         const float w0 = cross(b, c, p) / area, w1 = cross(c, a, p) / area, w2 = cross(a, b, p) / area;
         if ((w0 >= 0.0f) && (w1 >= 0.0f) && (w2 >= 0.0f))
         {
            put(image, x, y, color);
            covered[static_cast<std::size_t>(y) * image.size + x] = true;
         }
      }
   }
}

bool isCovered(const BakedImage& image, const std::vector<bool>& covered, const glm::vec2& p)
{
   const glm::ivec2 texel(glm::floor(p));
   return (texel.x >= 0) && (texel.y >= 0) && (texel.x < image.size) && (texel.y < image.size) &&
          covered[static_cast<std::size_t>(texel.y) * image.size + texel.x];
}

/// true for a chart edge with the chart on one side only; a cut whose sides still lie together is no outline
bool isOutline(const BakedImage& image, const std::vector<bool>& covered, const glm::vec2& a, const glm::vec2& b)
{
   const float length = glm::length(b - a);
   if (length <= 0.0f)
   {
      return false;
   }
   const glm::vec2 side = outline_probe * glm::vec2(a.y - b.y, b.x - a.x) / length;
   const glm::vec2 middle = 0.5f * (a + b);
   return !isCovered(image, covered, middle + side) || !isCovered(image, covered, middle - side);
}

void drawLine(BakedImage& image, const glm::vec2& a, const glm::vec2& b, const glm::vec3& color)
{
   const int steps = std::max(1, static_cast<int>(std::ceil(glm::length(b - a) * 2.0f)));
   for (int i = 0; i <= steps; ++i)
   {
      const glm::vec2 p = glm::mix(a, b, static_cast<float>(i) / static_cast<float>(steps));
      put(image, static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), color);
   }
}
}  // namespace

BakedImage drawUvLayout(const AutoUnwrapResult& result, int size)
{
   BakedImage image;
   image.size = size;
   image.rgba.resize(4 * static_cast<std::size_t>(size) * size);
   for (int y = 0; y < size; ++y)
   {
      for (int x = 0; x < size; ++x)
      {
         put(image, x, y, background);
      }
   }
   std::vector<bool> covered(static_cast<std::size_t>(size) * size, false);
   const auto& mesh = result.mesh;
   const auto pixel = [&](std::uint32_t v) { return mesh.uvs[v] * static_cast<float>(size); };
   std::map<std::pair<std::uint32_t, std::uint32_t>, int> edge_uses;
   for (std::size_t t = 0; (3 * t + 2) < mesh.indices.size(); ++t)
   {
      const auto* i = &mesh.indices[3 * t];
      const float stretch = (t < result.triangle_stretch.size()) ? result.triangle_stretch[t] : 0.0f;
      // below 0 the texture is stretched (fewer texels per mm): red, as the surface checker shows it
      fillTriangle(
         image, covered, pixel(i[0]), pixel(i[1]), pixel(i[2]), heat(0.5f - 0.5f * std::clamp(stretch / full_stretch, -1.0f, 1.0f))
      );
      for (int k = 0; k < 3; ++k)
      {
         const auto a = i[k];
         const auto b = i[(k + 1) % 3];
         ++edge_uses[{std::min(a, b), std::max(a, b)}];
      }
   }
   for (const auto& [edge, uses] : edge_uses)
   {
      if ((uses == 1) && isOutline(image, covered, pixel(edge.first), pixel(edge.second)))
      {
         drawLine(image, pixel(edge.first), pixel(edge.second), edge_color);
      }
   }
   return image;
}
