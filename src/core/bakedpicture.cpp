#include "core/bakedpicture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 8192
#define STBI_NO_STDIO
#include <stb_image.h>

namespace
{
using Color = std::array<float, 4>;

// uvec4 of constants. Drivers build shaders with long tables slowly, and past a few thousand they draw rubbish; the outlines
// and lists of a scene need room there too.
constexpr std::size_t max_constants = 768;
constexpr std::size_t max_constants_for_shape = 256;
constexpr std::size_t max_constants_for_colors = 512;
constexpr int bits_per_shape_texel = 4;
constexpr int bits_per_color_texel = 16;  // 4 each for red, green, blue and cover
constexpr int bits_per_constant = 128;
constexpr float steps = 15.0f;  // what 4 bits hold
constexpr float gamma = 2.2f;

struct Picture
{
   int width = 0;
   int height = 0;
   std::vector<Color> texels;  //!< red, green, blue and cover from 0 to 1, colours as in the file
};

Picture decoded(const std::string& file)
{
   Picture picture;
   int channels = 0;
   auto* pixels = stbi_load_from_memory(
      reinterpret_cast<const stbi_uc*>(file.data()), static_cast<int>(file.size()), &picture.width, &picture.height, &channels, 4
   );
   if (pixels == nullptr)
   {
      return {};
   }
   const auto count = static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height);
   picture.texels.resize(count);
   for (std::size_t i = 0; i < count; ++i)
   {
      for (std::size_t c = 0; c < 4; ++c)
      {
         picture.texels[i][c] = static_cast<float>(pixels[4 * i + c]) / 255.0f;
      }
   }
   stbi_image_free(pixels);
   return picture;
}

/// \brief returns the picture's one colour when it has only one wherever it covers anything.
bool hasOneColor(const Picture& picture, Color& color)
{
   constexpr float seen = 0.5f;
   constexpr float same = 0.05f;
   bool found = false;
   for (const auto& texel : picture.texels)
   {
      if (texel[3] < seen)
      {
         continue;
      }
      if (!found)
      {
         color = texel;
         found = true;
      }
      for (std::size_t c = 0; c < 3; ++c)
      {
         if (std::abs(texel[c] - color[c]) > same)
         {
            return false;
         }
      }
   }
   return found;
}

/// \brief the part of a picture that covers anything, in pixels.
struct Area
{
   int x = 0;
   int y = 0;
   int width = 0;
   int height = 0;
};

Area coveredArea(const Picture& picture)
{
   int left = picture.width;
   int top = picture.height;
   int right = -1;
   int bottom = -1;
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         if (picture.texels[static_cast<std::size_t>(y) * picture.width + x][3] > 0.0f)
         {
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = y;
         }
      }
   }
   return (right < 0) ? Area{0, 0, 1, 1} : Area{left, top, right - left + 1, bottom - top + 1};
}

Picture cut(const Picture& from, const Area& area)
{
   Picture to{area.width, area.height, {}};
   for (int y = 0; y < area.height; ++y)
   {
      const auto row = from.texels.begin() + (static_cast<std::ptrdiff_t>(area.y) + y) * from.width + area.x;
      to.texels.insert(to.texels.end(), row, row + area.width);
   }
   return to;
}

/// \brief averages the picture down to a size.
Picture shrunk(const Picture& from, int width, int height)
{
   Picture to{width, height, std::vector<Color>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), Color{})};
   for (int y = 0; y < height; ++y)
   {
      const int y0 = y * from.height / height;
      const int y1 = std::max((y + 1) * from.height / height, y0 + 1);
      for (int x = 0; x < width; ++x)
      {
         const int x0 = x * from.width / width;
         const int x1 = std::max((x + 1) * from.width / width, x0 + 1);
         Color sum{};
         for (int row = y0; row < y1; ++row)
         {
            for (int column = x0; column < x1; ++column)
            {
               const Color& texel = from.texels[static_cast<std::size_t>(row) * from.width + column];
               for (std::size_t c = 0; c < 3; ++c)
               {
                  sum[c] += texel[c] * texel[3];  // what covers nothing has no say in the colour
               }
               sum[3] += texel[3];
            }
         }
         Color& texel = to.texels[static_cast<std::size_t>(y) * width + x];
         for (std::size_t c = 0; c < 3; ++c)
         {
            texel[c] = sum[c] / std::max(sum[3], 1e-6f);
         }
         texel[3] = sum[3] / static_cast<float>((y1 - y0) * (x1 - x0));
      }
   }
   return to;
}

std::uint32_t fourBits(float value)
{
   return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * steps));
}

/// \brief packs the texels, the first one in the lowest bits.
std::vector<std::uint32_t> packed(const Picture& picture, bool shape_only)
{
   const std::size_t per_word = shape_only ? 8 : 2;
   std::vector<std::uint32_t> words(4 * ((picture.texels.size() + 4 * per_word - 1) / (4 * per_word)), 0u);
   for (std::size_t i = 0; i < picture.texels.size(); ++i)
   {
      const Color& texel = picture.texels[i];
      const std::uint32_t bits =
         shape_only ? fourBits(texel[3])
                    : (fourBits(texel[0]) | (fourBits(texel[1]) << 4) | (fourBits(texel[2]) << 8) | (fourBits(texel[3]) << 12));
      words[i / per_word] |= bits << ((shape_only ? bits_per_shape_texel : bits_per_color_texel) * (i % per_word));
   }
   return words;
}

std::string number(float value)
{
   char text[32];
   std::snprintf(text, sizeof(text), "%.4f", value);
   return text;
}

/// \brief the constants of one picture and the function that reads one of its texels.
std::string readerCode(const Picture& picture, bool shape_only, const Color& color, const std::string& index)
{
   const auto words = packed(picture, shape_only);
   const auto count = std::to_string(words.size() / 4);
   std::string code = "const uvec4 PICTURE_" + index + "[" + count + "] = uvec4[" + count + "](";
   for (std::size_t i = 0; i < words.size(); i += 4)
   {
      char text[64];
      std::snprintf(
         text, sizeof(text), "%suvec4(0x%xu,0x%xu,0x%xu,0x%xu)", (i == 0) ? "\n" : ",\n", words[i], words[i + 1], words[i + 2], words[i + 3]
      );
      code += text;
   }
   const std::string per_word = shape_only ? "8" : "2";
   const std::string bits = std::to_string(shape_only ? bits_per_shape_texel : bits_per_color_texel);
   code += ");\n\nvec4 pictureRead_" + index + "(ivec2 at)\n{\n";
   code += "   if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, ivec2(" + std::to_string(picture.width) + ", " +
           std::to_string(picture.height) + "))))\n   {\n      return vec4(0.0);\n   }\n";
   code += "   int i = at.y * " + std::to_string(picture.width) + " + at.x;\n";
   code += "   uint word = PICTURE_" + index + "[i / (4 * " + per_word + ")][(i / " + per_word + ") % 4] >> uint(" + bits + " * (i % " +
           per_word + "));\n";
   if (shape_only)
   {
      code += "   return vec4(" + number(std::pow(color[0], gamma)) + ", " + number(std::pow(color[1], gamma)) + ", " +
              number(std::pow(color[2], gamma)) + ", float(word & 15u) / 15.0);\n}\n\n";
   }
   else
   {
      code +=
         "   vec4 texel = vec4(word & 15u, (word >> 4) & 15u, (word >> 8) & 15u, (word >> 12) & 15u) / 15.0;\n"
         "   return vec4(pow(texel.rgb, vec3(2.2)), texel.a);\n}\n\n";
   }
   return code;
}
}  // namespace

namespace bakedpicture
{
Code write(const std::vector<std::string>& files, const std::vector<std::string>& names)
{
   Code code;
   std::string sizes;
   std::string places;
   std::string reads;
   const auto share = max_constants / std::max<std::size_t>(files.size(), 1);
   for (std::size_t i = 0; i < files.size(); ++i)
   {
      const auto index = std::to_string(i);
      const std::string when = "   if (picture == " + index + ") ";
      const Picture whole = decoded(files[i]);
      if (whole.texels.empty())
      {
         code.left_out.push_back("the picture \"" + names[i] + "\" could not be read");
         continue;
      }
      const Area area = coveredArea(whole);
      const Picture picture = cut(whole, area);
      Color color{};
      const bool shape_only = hasOneColor(picture, color);
      const auto room = std::min(share, shape_only ? max_constants_for_shape : max_constants_for_colors) * bits_per_constant;
      const auto texels = static_cast<double>(room) / (shape_only ? bits_per_shape_texel : bits_per_color_texel);
      const double scale = std::min(1.0, std::sqrt(texels / static_cast<double>(picture.texels.size())));
      const int width = std::max(static_cast<int>(area.width * scale), 1);
      const int height = std::max(static_cast<int>(area.height * scale), 1);
      if (scale < 1.0)
      {
         code.notes.push_back(
            "the picture \"" + names[i] + "\" is made smaller, " + std::to_string(width) + " x " + std::to_string(height) +
            " pixels, because the code has to carry it"
         );
      }
      code.text += readerCode(shrunk(picture, width, height), shape_only, color, index);
      sizes += when + "return vec2(" + std::to_string(whole.width) + ".0, " + std::to_string(whole.height) + ".0);\n";
      const auto across = static_cast<float>(whole.width) / static_cast<float>(area.width);
      const auto down = static_cast<float>(whole.height) / static_cast<float>(area.height);
      places += when + "return (uv * vec2(" + number(across) + ", " + number(down) + ") - vec2(" +
                number(static_cast<float>(area.x) / static_cast<float>(area.width)) + ", " +
                number(static_cast<float>(area.y) / static_cast<float>(area.height)) + ")) * vec2(" + std::to_string(width) + ".0, " +
                std::to_string(height) + ".0);\n";
      reads += when + "return pictureRead_" + index + "(at);\n";
   }
   code.text += "vec2 pictureSize(int picture)\n{\n" + sizes + "   return vec2(1.0);\n}\n\n";
   // the place in the stored texels; only the part of the picture that covers anything is stored
   code.text += "vec2 picturePlace(int picture, vec2 uv)\n{\n" + places + "   return uv;\n}\n\n";
   code.text += "vec4 pictureRead(int picture, ivec2 at)\n{\n" + reads + "   return vec4(0.0);\n}\n\n";
   // smooth between the texels, where nothing is covered without a say in the colour
   code.text +=
      "vec4 pictureTexel(int picture, vec2 uv)\n{\n"
      "   vec2 at = picturePlace(picture, fract(uv)) - 0.5;\n"
      "   ivec2 low = ivec2(floor(at));\n"
      "   vec2 part = at - floor(at);\n"
      "   vec4 sum = vec4(0.0);\n"
      "   for (int i = 0; i < 4; i++)\n   {\n"
      "      ivec2 corner = ivec2(i & 1, i >> 1);\n"
      "      vec2 share = mix(1.0 - part, part, vec2(corner));\n"
      "      vec4 texel = pictureRead(picture, low + corner);\n"
      "      sum += vec4(texel.rgb * texel.a, texel.a) * share.x * share.y;\n   }\n"
      "   return vec4(sum.rgb / max(sum.a, 1e-5), sum.a);\n}\n\n";
   return code;
}
}  // namespace bakedpicture
