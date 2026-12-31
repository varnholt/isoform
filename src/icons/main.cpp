/// Draws the editor's icons from their Isoform scenes (resources/icons), on the CPU, so it needs no graphics card.
/// usage: make_icons <icons folder> <output folder>
///
/// Every scene has up to three groups under its root, named Light, Colour and Dark: the pale part of the symbol, the part in
/// the style's colour and its dark details. The scene is seen from above, as in the Top view. Each part keeps a few flat tones
/// and gets a dark line around it, measured in final pixels, so the lines stay crisp at every size.
/// Scenes in shapes/ show a solid and keep their full shading; those in symbols/ are plain signs, which get only a hint of it
/// when they are small. styles.json holds the colours of every style and the sizes to draw.
///
/// The icons folder also gets a new sheets/: one picture per style with all icons, which the editor has built in.

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/filepaths.h"
#include "core/nodelibrary.h"
#include "core/parallelfor.h"
#include "core/scene.h"
#include "core/scenejson.h"
#include "cpusdf/cpuscene.h"

namespace
{
namespace fs = std::filesystem;

enum class Part : std::uint8_t
{
   None,
   Light,
   Colour,
   Dark,
};

constexpr std::array<const char*, 3> part_names{"Light", "Colour", "Dark"};

constexpr float view_half_size = 20.0f;  // millimetres an icon may reach from the scene's middle
constexpr float ray_top = 30.0f;
constexpr float ray_length = 60.0f;
constexpr int probe_size = 160;    // rays per side to find an icon's outline
constexpr int picture_size = 512;  // rays per side of the picture all sizes are made from
constexpr int small_icon = 30;     // pixels; symbols below it get only a hint of shade
constexpr int overview_size = 40;  // pixels of the icons in the overview pictures
constexpr int overview_columns = 12;
constexpr int sheet_width = 1024;
constexpr int largest_sheet_icon = 64;  // pixels; larger icons are for looking at, not for the interface
const glm::vec3 towards_light = glm::normalize(glm::vec3{-0.43f, 0.61f, 0.67f});  // from the upper left

/// what one ray from above meets
struct Hit
{
   Part part = Part::None;
   float light = 0.0f;  //!< 0 turned away from the light, 1 facing it
};

struct Picture
{
   int size = 0;
   std::vector<Hit> hits;
};

struct Style
{
   std::string name;
   std::array<glm::vec3, 3> light;   //!< tones of the light part: lit, half shade, shade
   std::array<glm::vec3, 3> colour;  //!< tones of the coloured part
   glm::vec3 line;
};

struct Styles
{
   std::vector<Style> styles;
   std::vector<int> sizes;
};

struct Icon
{
   std::string name;
   bool shape = false;  //!< a solid with its full shading, not a sign
   Picture picture;
};

struct Pixels
{
   int width = 0;
   int height = 0;
   std::vector<std::uint8_t> rgba;
};

/// \brief the parts of one icon scene, ready to be measured.
class IconScene
{
public:
   IconScene(const fs::path& path, const NodeLibrary& library)
   {
      const auto data = readSceneJson(pathToUtf8(path));
      if (!data)
      {
         throw std::runtime_error(data.error());
      }
      Scene scene;
      std::string error;
      if (!sceneFromJson(*data, library, scene, error))
      {
         throw std::runtime_error(pathToUtf8(path) + ": " + error);
      }
      for (const auto& child : scene.root().children)
      {
         if (child.kind == SceneObject::Kind::Light)
         {
            continue;  // lamps are only for looking at the scene in the editor
         }
         const auto name = std::ranges::find(part_names, child.name);
         if (name == part_names.end())
         {
            throw std::runtime_error(pathToUtf8(path) + ": \"" + child.name + "\" is not one of the groups Light, Colour and Dark");
         }
         auto sdf = std::make_unique<CpuObjectSdf>(scene, library, child.id);
         if (!sdf->valid())
         {
            throw std::runtime_error(pathToUtf8(path) + ": " + sdf->errors().front());
         }
         _parts.push_back({static_cast<Part>(name - part_names.begin() + 1), std::move(sdf)});
      }
   }

   /// \brief looks down from above on a point of the ground plane.
   Hit look(const glm::vec2& at) const
   {
      constexpr int max_steps = 400;
      constexpr float touching = 0.004f;
      constexpr float step_share = 0.8f;  // stretched and subtracted shapes report distances that are a little too long
      float travelled = 0.0f;
      for (int step = 0; (step < max_steps) && (travelled < ray_length); ++step)
      {
         const glm::vec3 point{at.x, at.y, ray_top - travelled};
         const auto [part, distance] = nearest(point);
         if (distance < touching)
         {
            return {part, std::max(0.0f, glm::dot(normal(point), towards_light))};
         }
         travelled += distance * step_share;
      }
      return {};
   }

private:
   struct PartSdf
   {
      Part part;
      std::unique_ptr<CpuObjectSdf> sdf;
   };

   std::pair<Part, float> nearest(const glm::vec3& point) const
   {
      std::pair<Part, float> best{Part::None, std::numeric_limits<float>::max()};
      for (const auto& part : _parts)
      {
         const float distance = part.sdf->distance(point);
         if (distance < best.second)
         {
            best = {part.part, distance};
         }
      }
      return best;
   }

   glm::vec3 normal(const glm::vec3& point) const
   {
      constexpr float offset = 0.03f;
      const auto along = [&](const glm::vec3& axis) { return nearest(point + axis).second - nearest(point - axis).second; };
      return glm::normalize(glm::vec3{along({offset, 0, 0}), along({0, offset, 0}), along({0, 0, offset})} + glm::vec3{0, 0, 1e-9f});
   }

   std::vector<PartSdf> _parts;
};

/// \brief photographs a square of the ground plane. Rays the filter rejects are known to meet nothing.
template <typename Filter>
Picture photograph(const IconScene& scene, const glm::vec2& middle, float half, int size, const Filter& may_hit)
{
   Picture picture{size, std::vector<Hit>(static_cast<std::size_t>(size) * size)};
   parallelFor(
      size,
      [&](std::size_t y)
      {
         for (int x = 0; x < size; ++x)
         {
            const glm::vec2 offset{(x + 0.5f) / size * 2.0f - 1.0f, 1.0f - (y + 0.5f) / size * 2.0f};
            const auto at = middle + offset * half;
            if (may_hit(at))
            {
               picture.hits[y * size + x] = scene.look(at);
            }
         }
      }
   );
   return picture;
}

/// \brief the icon in the middle of its picture, as large as fits.
Picture fittedPicture(const IconScene& scene, const std::string& name)
{
   const auto probe = photograph(scene, {0, 0}, view_half_size, probe_size, [](const glm::vec2&) { return true; });
   glm::ivec2 first{probe_size, probe_size};
   glm::ivec2 last{-1, -1};
   for (int y = 0; y < probe_size; ++y)
   {
      for (int x = 0; x < probe_size; ++x)
      {
         if (probe.hits[static_cast<std::size_t>(y) * probe_size + x].part != Part::None)
         {
            first = {std::min(first.x, x), std::min(first.y, y)};
            last = {std::max(last.x, x), std::max(last.y, y)};
         }
      }
   }
   if (last.x < 0)
   {
      throw std::runtime_error(name + ": nothing to see from above");
   }
   if ((first.x == 0) || (first.y == 0) || (last.x == probe_size - 1) || (last.y == probe_size - 1))
   {
      throw std::runtime_error(name + ": reaches further than 20 mm from the middle of the scene");
   }
   const float cell = 2.0f * view_half_size / probe_size;
   const glm::vec2 middle{(first.x + last.x + 1) * 0.5f * cell - view_half_size, view_half_size - (first.y + last.y + 1) * 0.5f * cell};
   const float half = std::max(last.x - first.x + 1, last.y - first.y + 1) * 0.5f * cell;
   // rays that pass close by a shape take the longest, so those with nothing around them in the probe are left out
   const auto near_something = [&](const glm::vec2& at)
   {
      const auto px = static_cast<int>((at.x + view_half_size) / cell);
      const auto py = static_cast<int>((view_half_size - at.y) / cell);
      for (int y = std::max(0, py - 1); y <= std::min(probe_size - 1, py + 1); ++y)
      {
         for (int x = std::max(0, px - 1); x <= std::min(probe_size - 1, px + 1); ++x)
         {
            if (probe.hits[static_cast<std::size_t>(y) * probe_size + x].part != Part::None)
            {
               return true;
            }
         }
      }
      return false;
   };
   return photograph(scene, middle, half, picture_size, near_something);
}

/// \brief for every pixel of a square, the distance in pixels to the nearest marked one (Felzenszwalb and Huttenlocher).
std::vector<float> distanceTo(const std::vector<bool>& marked, int size)
{
   constexpr float far = 1e12f;
   std::vector<float> squared(marked.size());
   std::ranges::transform(marked, squared.begin(), [](bool mark) { return mark ? 0.0f : far; });
   std::vector<float> line(size);
   std::vector<int> parabolas(size);
   std::vector<float> borders(size + 1);
   const auto pass = [&](std::size_t start, std::size_t stride)
   {
      for (int i = 0; i < size; ++i)
      {
         line[i] = squared[start + i * stride];
      }
      int last = 0;
      parabolas[0] = 0;
      borders[0] = -far;
      borders[1] = far;
      for (int q = 1; q < size; ++q)
      {
         const auto meet = [&](int p)
         { return static_cast<float>(((double(line[q]) + double(q) * q) - (double(line[p]) + double(p) * p)) / (2.0 * (q - p))); };
         float border = meet(parabolas[last]);
         while ((last > 0) && (border <= borders[last]))
         {
            --last;
            border = meet(parabolas[last]);
         }
         ++last;
         parabolas[last] = q;
         borders[last] = border;
         borders[last + 1] = far;
      }
      for (int q = 0, k = 0; q < size; ++q)
      {
         while (borders[k + 1] < q)
         {
            ++k;
         }
         const float offset = static_cast<float>(q - parabolas[k]);
         squared[start + q * stride] = offset * offset + line[parabolas[k]];
      }
   };
   for (int i = 0; i < size; ++i)
   {
      pass(i, size);
   }
   for (int i = 0; i < size; ++i)
   {
      pass(static_cast<std::size_t>(i) * size, 1);
   }
   std::ranges::transform(squared, squared.begin(), [](float value) { return std::sqrt(value); });
   return squared;
}

int toneOf(float light, bool plain)
{
   constexpr float lit = 0.60f;
   constexpr float half_shade = 0.27f;
   if (plain)
   {
      return (light > half_shade) ? 0 : 1;
   }
   return (light > lit) ? 0 : ((light > half_shade) ? 1 : 2);
}

/// \brief draws an icon at its final size: flat tones, dark lines between and around the parts.
Pixels finish(const Icon& icon, const Style& style, int size)
{
   const int scale = (size < 100) ? 8 : 4;  // drawn larger and averaged, for smooth edges
   const int canvas = size * scale;
   const float line_width = (0.55f + 0.03f * size) * scale;
   const float inner = canvas - 2.0f * line_width;
   std::vector<Hit> hits(static_cast<std::size_t>(canvas) * canvas);
   for (int y = 0; y < canvas; ++y)
   {
      for (int x = 0; x < canvas; ++x)
      {
         const int px = static_cast<int>(std::floor((x + 0.5f - line_width) / inner * icon.picture.size));
         const int py = static_cast<int>(std::floor((y + 0.5f - line_width) / inner * icon.picture.size));
         if ((px >= 0) && (py >= 0) && (px < icon.picture.size) && (py < icon.picture.size))
         {
            hits[static_cast<std::size_t>(y) * canvas + x] = icon.picture.hits[static_cast<std::size_t>(py) * icon.picture.size + px];
         }
      }
   }
   const auto distanceToParts = [&](auto wanted)
   {
      std::vector<bool> marked(hits.size());
      std::ranges::transform(hits, marked.begin(), [&](const Hit& hit) { return wanted(hit.part); });
      return distanceTo(marked, canvas);
   };
   const auto to_light = distanceToParts([](Part part) { return part == Part::Light; });
   const auto to_colour = distanceToParts([](Part part) { return part == Part::Colour; });
   const auto to_any = distanceToParts([](Part part) { return part != Part::None; });

   const bool plain = !icon.shape && (size < small_icon);
   constexpr float seam_share = 0.4f;  // the line between two parts, on each side
   const auto colourAt = [&](std::size_t i)
   {
      const bool seam = (to_light[i] <= line_width * seam_share) && (to_colour[i] <= line_width * seam_share);
      if (seam || (hits[i].part == Part::None) || (hits[i].part == Part::Dark))
      {
         return style.line;
      }
      return ((hits[i].part == Part::Light) ? style.light : style.colour)[toneOf(hits[i].light, plain)];
   };
   Pixels pixels{size, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size * 4)};
   for (int y = 0; y < size; ++y)
   {
      for (int x = 0; x < size; ++x)
      {
         glm::vec3 sum{0.0f};
         int covered = 0;
         for (int sy = 0; sy < scale; ++sy)
         {
            for (int sx = 0; sx < scale; ++sx)
            {
               const auto i = static_cast<std::size_t>(y * scale + sy) * canvas + x * scale + sx;
               if (to_any[i] <= line_width)
               {
                  sum += colourAt(i);
                  ++covered;
               }
            }
         }
         auto* pixel = &pixels.rgba[(static_cast<std::size_t>(y) * size + x) * 4];
         if (covered > 0)
         {
            const auto colour = sum / static_cast<float>(covered);
            pixel[0] = static_cast<std::uint8_t>(std::lround(colour.r));
            pixel[1] = static_cast<std::uint8_t>(std::lround(colour.g));
            pixel[2] = static_cast<std::uint8_t>(std::lround(colour.b));
            pixel[3] = static_cast<std::uint8_t>(std::lround(255.0f * covered / (scale * scale)));
         }
      }
   }
   return pixels;
}

void writePng(const fs::path& path, const Pixels& pixels)
{
   std::ofstream file(path, std::ios::binary);
   const auto append = [](void* target, void* data, int size)
   { static_cast<std::ofstream*>(target)->write(static_cast<char*>(data), size); };
   const int written = stbi_write_png_to_func(append, &file, pixels.width, pixels.height, 4, pixels.rgba.data(), pixels.width * 4);
   if ((written == 0) || !file)
   {
      throw std::runtime_error("cannot write " + pathToUtf8(path));
   }
}

/// a picture with at most 256 colours, each pixel naming one of them
struct IndexedPixels
{
   int width = 0;
   int height = 0;
   std::vector<std::array<std::uint8_t, 4>> palette;
   std::vector<std::uint8_t> indices;
};

/// \brief merges colours that look alike until 256 are left: those in the same cell of a grid, as fine as possible, become
/// their average.
IndexedPixels withFewColours(const Pixels& pixels)
{
   constexpr std::size_t most_colours = 256;
   struct Cell
   {
      std::array<std::uint64_t, 4> sum{};
      std::uint64_t count = 0;
      std::uint8_t index = 0;
   };
   const auto cellOf = [&](std::size_t pixel, int step)
   {
      std::array<int, 4> cell{};
      for (std::size_t c = 0; c < cell.size(); ++c)
      {
         cell[c] = (pixels.rgba[pixel * 4 + c] + step / 2) / step;
      }
      return cell;
   };
   const std::size_t pixel_count = pixels.rgba.size() / 4;
   std::map<std::array<int, 4>, Cell> cells;
   int step = 0;
   do
   {
      ++step;
      cells.clear();
      for (std::size_t i = 0; (i < pixel_count) && (cells.size() <= most_colours); ++i)
      {
         auto& cell = cells[cellOf(i, step)];
         ++cell.count;
         for (std::size_t c = 0; c < cell.sum.size(); ++c)
         {
            cell.sum[c] += pixels.rgba[i * 4 + c];
         }
      }
   } while (cells.size() > most_colours);

   IndexedPixels result{pixels.width, pixels.height, {}, std::vector<std::uint8_t>(pixel_count)};
   for (auto& [key, cell] : cells)
   {
      cell.index = static_cast<std::uint8_t>(result.palette.size());
      auto& colour = result.palette.emplace_back();
      std::ranges::transform(
         cell.sum, colour.begin(), [&](std::uint64_t sum) { return static_cast<std::uint8_t>((sum + cell.count / 2) / cell.count); }
      );
   }
   for (std::size_t i = 0; i < pixel_count; ++i)
   {
      result.indices[i] = cells.at(cellOf(i, step)).index;
   }
   return result;
}

/// \brief writes a PNG with a palette, which stb_image_write does not offer.
void writePng(const fs::path& path, const IndexedPixels& pixels)
{
   using Bytes = std::vector<std::uint8_t>;
   std::ofstream file(path, std::ios::binary);
   const auto write = [&](const Bytes& bytes)
   { file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); };
   const auto appendNumber = [](Bytes& bytes, std::uint32_t number)
   {
      for (const int shift : {24, 16, 8, 0})
      {
         bytes.push_back(static_cast<std::uint8_t>(number >> shift));
      }
   };
   const auto writeChunk = [&](const std::string& type, const Bytes& data)
   {
      Bytes length;
      appendNumber(length, static_cast<std::uint32_t>(data.size()));
      Bytes content(type.begin(), type.end());
      content.insert(content.end(), data.begin(), data.end());
      appendNumber(content, stbiw__crc32(content.data(), static_cast<int>(content.size())));
      write(length);
      write(content);
   };

   Bytes header;
   appendNumber(header, static_cast<std::uint32_t>(pixels.width));
   appendNumber(header, static_cast<std::uint32_t>(pixels.height));
   constexpr std::uint8_t bits = 8;
   constexpr std::uint8_t with_palette = 3;
   header.insert(header.end(), {bits, with_palette, 0, 0, 0});
   Bytes colours;
   Bytes opacities;
   for (const auto& colour : pixels.palette)
   {
      colours.insert(colours.end(), colour.begin(), colour.begin() + 3);
      opacities.push_back(colour[3]);
   }
   Bytes rows;
   for (int y = 0; y < pixels.height; ++y)
   {
      rows.push_back(0);  // the row is stored as it is
      const auto row = pixels.indices.begin() + static_cast<std::ptrdiff_t>(y) * pixels.width;
      rows.insert(rows.end(), row, row + pixels.width);
   }
   constexpr int thorough = 64;  // stb's setting for how long to look for repeats; its default is 8
   int packed_size = 0;
   const std::unique_ptr<unsigned char, decltype(&std::free)> packed(
      stbi_zlib_compress(rows.data(), static_cast<int>(rows.size()), &packed_size, thorough), &std::free
   );
   if (!packed)
   {
      throw std::runtime_error("cannot compress " + pathToUtf8(path));
   }

   write({0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'});
   writeChunk("IHDR", header);
   writeChunk("PLTE", colours);
   writeChunk("tRNS", opacities);
   writeChunk("IDAT", Bytes(packed.get(), packed.get() + packed_size));
   writeChunk("IEND", {});
   if (!file)
   {
      throw std::runtime_error("cannot write " + pathToUtf8(path));
   }
}

glm::vec3 colourFrom(const nlohmann::json& hex)
{
   const auto text = hex.get<std::string>();
   if ((text.size() != 7) || (text[0] != '#'))
   {
      throw std::runtime_error("styles.json: " + text + " is not a colour like #ff8800");
   }
   const auto value = std::stoul(text.substr(1), nullptr, 16);
   return {static_cast<float>((value >> 16) & 255), static_cast<float>((value >> 8) & 255), static_cast<float>(value & 255)};
}

Styles readStyles(const fs::path& path)
{
   std::ifstream file(path);
   if (!file)
   {
      throw std::runtime_error("cannot read " + pathToUtf8(path));
   }
   const auto data = nlohmann::json::parse(file);
   const auto tones = [](const nlohmann::json& list)
   { return std::array<glm::vec3, 3>{colourFrom(list.at(0)), colourFrom(list.at(1)), colourFrom(list.at(2))}; };
   Styles result{{}, data.at("sizes").get<std::vector<int>>()};
   for (const auto& style : data.at("styles"))
   {
      result.styles.push_back(
         {style.at("name").get<std::string>(), tones(style.at("light")), tones(style.at("colour")), colourFrom(style.at("line"))}
      );
   }
   return result;
}

std::vector<fs::path> scenesIn(const fs::path& folder)
{
   std::vector<fs::path> scenes;
   for (const auto& entry : fs::directory_iterator(folder))
   {
      if (entry.path().extension() == ".isoform")
      {
         scenes.push_back(entry.path());
      }
   }
   std::ranges::sort(scenes);
   return scenes;
}

/// \brief all icons of a style on the dark and the light theme's button colour, to look them over.
void writeOverview(const fs::path& path, const std::vector<Icon>& icons, const Style& style)
{
   constexpr int cell = overview_size + 12;
   constexpr std::array<glm::vec3, 2> buttons{{{49, 50, 57}, {226, 228, 233}}};
   const int rows = (static_cast<int>(icons.size()) + overview_columns - 1) / overview_columns;
   Pixels sheet{overview_columns * cell, 2 * rows * cell, {}};
   sheet.rgba.resize(static_cast<std::size_t>(sheet.width) * sheet.height * 4);
   for (std::size_t i = 0; i < sheet.rgba.size(); i += 4)
   {
      const auto& button = buttons[(i / 4 / sheet.width) / (rows * cell)];
      sheet.rgba[i] = static_cast<std::uint8_t>(button.r);
      sheet.rgba[i + 1] = static_cast<std::uint8_t>(button.g);
      sheet.rgba[i + 2] = static_cast<std::uint8_t>(button.b);
      sheet.rgba[i + 3] = 255;
   }
   for (std::size_t n = 0; n < icons.size(); ++n)
   {
      const auto pixels = finish(icons[n], style, overview_size);
      for (int theme = 0; theme < 2; ++theme)
      {
         const int left = static_cast<int>(n) % overview_columns * cell + (cell - overview_size) / 2;
         const int top = (theme * rows + static_cast<int>(n) / overview_columns) * cell + (cell - overview_size) / 2;
         for (int y = 0; y < overview_size; ++y)
         {
            for (int x = 0; x < overview_size; ++x)
            {
               const auto* from = &pixels.rgba[(static_cast<std::size_t>(y) * overview_size + x) * 4];
               auto* to = &sheet.rgba[(static_cast<std::size_t>(top + y) * sheet.width + left + x) * 4];
               for (int c = 0; c < 3; ++c)
               {
                  to[c] = static_cast<std::uint8_t>((from[c] * from[3] + to[c] * (255 - from[3]) + 127) / 255);
               }
            }
         }
      }
   }
   writePng(path, sheet);
}

/// \brief all icons of a style in the sizes the interface uses: one block per size, each filled row by row.
class Sheet
{
public:
   Sheet(const std::vector<int>& sizes, std::size_t icon_count)
   {
      int height = 0;
      for (const int size : sizes)
      {
         const int columns = sheet_width / size;
         _tops[size] = height;
         height += (static_cast<int>(icon_count) + columns - 1) / columns * size;
      }
      _pixels = {sheet_width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(sheet_width) * height * 4)};
   }

   void place(const Pixels& icon, std::size_t index)
   {
      const int size = icon.width;
      const int columns = sheet_width / size;
      const int left = static_cast<int>(index) % columns * size;
      const int top = _tops.at(size) + static_cast<int>(index) / columns * size;
      for (int y = 0; y < size; ++y)
      {
         const auto row = icon.rgba.begin() + static_cast<std::ptrdiff_t>(y) * size * 4;
         std::copy_n(row, size * 4, _pixels.rgba.begin() + (static_cast<std::ptrdiff_t>(top + y) * sheet_width + left) * 4);
      }
   }

   const Pixels& pixels() const
   {
      return _pixels;
   }

private:
   std::map<int, int> _tops;  //!< first row of each size's block
   Pixels _pixels;
};

/// \brief tells the editor where the icons are in the sheets.
void writeSheetLayout(const fs::path& path, const std::vector<Icon>& icons, const std::vector<int>& sizes)
{
   nlohmann::ordered_json layout{{"width", sheet_width}, {"sizes", sizes}, {"names", nlohmann::ordered_json::array()}};
   for (const auto& icon : icons)
   {
      layout["names"].push_back(icon.name);
   }
   std::ofstream file(path, std::ios::binary);
   file << layout.dump(1) << '\n';
   if (!file)
   {
      throw std::runtime_error("cannot write " + pathToUtf8(path));
   }
}

void makeIcons(const fs::path& source, const fs::path& output)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto styles = readStyles(source / "styles.json");
   std::vector<Icon> icons;
   for (const auto* folder : {"symbols", "shapes"})
   {
      for (const auto& path : scenesIn(source / folder))
      {
         const auto name = pathToUtf8(path.stem());
         icons.push_back({name, std::string(folder) == "shapes", fittedPicture(IconScene(path, library), name)});
      }
   }
   std::ranges::sort(icons, {}, &Icon::name);
   for (const auto& style : styles.styles)
   {
      for (const int size : styles.sizes)
      {
         fs::create_directories(output / style.name / std::to_string(size));
      }
   }
   std::vector<int> sheet_sizes;
   std::ranges::copy_if(styles.sizes, std::back_inserter(sheet_sizes), [](int size) { return size <= largest_sheet_icon; });
   std::vector<Sheet> sheets(styles.styles.size(), Sheet(sheet_sizes, icons.size()));
   const std::size_t size_count = styles.sizes.size();
   for (std::size_t n = 0; n < icons.size(); ++n)
   {
      const auto& icon = icons[n];
      std::vector<Pixels> finished(styles.styles.size() * size_count);
      parallelFor(
         finished.size(), [&](std::size_t i) { finished[i] = finish(icon, styles.styles[i / size_count], styles.sizes[i % size_count]); }
      );
      for (std::size_t i = 0; i < finished.size(); ++i)
      {
         writePng(output / styles.styles[i / size_count].name / std::to_string(finished[i].width) / (icon.name + ".png"), finished[i]);
         if (finished[i].width <= largest_sheet_icon)
         {
            sheets[i / size_count].place(finished[i], n);
         }
      }
   }
   const auto sheet_folder = source / "sheets";
   fs::create_directories(sheet_folder);
   writeSheetLayout(sheet_folder / "icons.json", icons, sheet_sizes);
   for (std::size_t i = 0; i < sheets.size(); ++i)
   {
      writePng(sheet_folder / (styles.styles[i].name + ".png"), withFewColours(sheets[i].pixels()));
      writeOverview(output / ("overview_" + styles.styles[i].name + ".png"), icons, styles.styles[i]);
   }
   std::printf(
      "%zu icons, %zu styles, %zu sizes in %s\n", icons.size(), styles.styles.size(), styles.sizes.size(), pathToUtf8(output).c_str()
   );
}
}  // namespace

int main(int argc, char** argv)
{
   if (argc != 3)
   {
      std::fprintf(stderr, "usage: make_icons <icons folder> <output folder>\n");
      return EXIT_FAILURE;
   }
   try
   {
      makeIcons(argv[1], argv[2]);
   }
   catch (const std::exception& error)
   {
      std::fprintf(stderr, "make_icons: %s\n", error.what());
      return EXIT_FAILURE;
   }
   return EXIT_SUCCESS;
}
