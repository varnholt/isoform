#include "core/iconpicture.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <nlohmann/json.hpp>
#include <stdexcept>

#include "core/distancetransform.h"

namespace
{
const glm::vec3 towards_light = glm::normalize(glm::vec3{-0.43f, 0.61f, 0.67f});  // from the upper left

constexpr std::size_t line_colour = 0;
constexpr std::size_t light_colours = 1;  // the first of three tones
constexpr std::size_t coloured_colours = 4;

// the grey of each part and tone in a file, apart enough to tell them from each other by eye
constexpr std::array<std::array<std::uint8_t, 3>, 4> greys_of{{{0, 0, 0}, {255, 235, 215}, {190, 140, 90}, {40, 40, 40}}};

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
}  // namespace

namespace iconpicture
{
std::uint8_t toneOf(const glm::vec3& normal)
{
   constexpr float lit = 0.60f;
   constexpr float half_shade = 0.27f;
   const float light = glm::dot(normal, towards_light);
   return (light > lit) ? 0 : ((light > half_shade) ? 1 : 2);
}

Picture cropped(const Picture& picture)
{
   glm::ivec2 first(picture.size);
   glm::ivec2 last(-1);
   for (int y = 0; y < picture.size; ++y)
   {
      for (int x = 0; x < picture.size; ++x)
      {
         if (picture.hits[static_cast<std::size_t>(y) * picture.size + x].part != Part::None)
         {
            first = glm::min(first, glm::ivec2(x, y));
            last = glm::max(last, glm::ivec2(x, y));
         }
      }
   }
   if (last.x < 0)
   {
      return picture;
   }
   const auto extent = last - first + 1;
   const int size = std::max(extent.x, extent.y);
   const auto corner = first - (size - extent) / 2;
   Picture result{size, std::vector<Hit>(static_cast<std::size_t>(size) * size)};
   for (int y = first.y; y <= last.y; ++y)
   {
      const auto from = picture.hits.begin() + static_cast<std::ptrdiff_t>(y) * picture.size + first.x;
      std::copy_n(from, extent.x, result.hits.begin() + static_cast<std::ptrdiff_t>(y - corner.y) * size + (first.x - corner.x));
   }
   return result;
}

std::vector<std::uint8_t> toGreys(const Picture& picture)
{
   std::vector<std::uint8_t> greys(picture.hits.size());
   std::ranges::transform(
      picture.hits, greys.begin(), [](const Hit& hit) { return greys_of[static_cast<std::size_t>(hit.part)][hit.tone]; }
   );
   return greys;
}

Picture fromGreys(const std::vector<std::uint8_t>& greys)
{
   const int size = static_cast<int>(std::lround(std::sqrt(static_cast<double>(greys.size()))));
   if (static_cast<std::size_t>(size) * size != greys.size())
   {
      return {};
   }
   std::array<Hit, 256> hits{};
   for (std::size_t part = 0; part < greys_of.size(); ++part)
   {
      for (std::size_t tone = greys_of[part].size(); tone-- > 0;)  // the first of equal greys counts
      {
         hits[greys_of[part][tone]] = {static_cast<Part>(part), static_cast<std::uint8_t>(tone)};
      }
   }
   Picture picture{size, std::vector<Hit>(greys.size())};
   std::ranges::transform(greys, picture.hits.begin(), [&](std::uint8_t grey) { return hits[grey]; });
   return picture;
}

Coverage cover(const Picture& picture, int size, bool plain_shade)
{
   const int scale = (size < 100) ? 8 : 4;  // drawn larger and averaged, for smooth edges
   const int canvas = size * scale;
   const float line_width = (0.55f + 0.03f * static_cast<float>(size)) * static_cast<float>(scale);
   const float inner = static_cast<float>(canvas) - 2.0f * line_width;
   // the picture's row or column under each one of the canvas, or -1 in the margin for the line
   std::vector<int> source(static_cast<std::size_t>(canvas));
   for (int i = 0; i < canvas; ++i)
   {
      const int at = static_cast<int>(std::floor((static_cast<float>(i) + 0.5f - line_width) / inner * static_cast<float>(picture.size)));
      source[static_cast<std::size_t>(i)] = (at < picture.size) ? std::max(at, -1) : -1;
   }
   std::vector<Hit> hits(static_cast<std::size_t>(canvas) * canvas);
   for (int y = 0; y < canvas; ++y)
   {
      for (int x = 0; x < canvas; ++x)
      {
         const int px = source[static_cast<std::size_t>(x)];
         const int py = source[static_cast<std::size_t>(y)];
         if ((px >= 0) && (py >= 0))
         {
            hits[static_cast<std::size_t>(y) * canvas + x] = picture.hits[static_cast<std::size_t>(py) * picture.size + px];
         }
      }
   }
   const auto distanceTo = [&](auto wanted)
   {
      std::vector<float> squared(hits.size());
      std::ranges::transform(hits, squared.begin(), [&](const Hit& hit) { return wanted(hit.part) ? 0.0f : distancetransform::far(); });
      distancetransform::squaredDistances(squared, {canvas, canvas, 1});
      return squared;
   };
   const auto shows = [&](Part part) { return std::ranges::any_of(hits, [part](const Hit& hit) { return hit.part == part; }); };
   const auto to_any = distanceTo([](Part part) { return part != Part::None; });
   std::vector<float> to_light;
   std::vector<float> to_colour;
   if (shows(Part::Light) && shows(Part::Colour))
   {
      to_light = distanceTo([](Part part) { return part == Part::Light; });
      to_colour = distanceTo([](Part part) { return part == Part::Colour; });
   }

   constexpr float seam_share = 0.4f;  // the line between two parts, on each side
   const float line_squared = line_width * line_width;
   const float seam_squared = line_squared * seam_share * seam_share;
   const auto colourAt = [&](std::size_t i)
   {
      const bool seam = !to_light.empty() && (to_light[i] <= seam_squared) && (to_colour[i] <= seam_squared);
      if (seam || (hits[i].part == Part::None) || (hits[i].part == Part::Dark))
      {
         return line_colour;
      }
      const std::size_t tone = plain_shade ? ((hits[i].tone < 2) ? 0 : 1) : hits[i].tone;
      return ((hits[i].part == Part::Light) ? light_colours : coloured_colours) + tone;
   };
   Coverage result{size, scale * scale, {}};
   result.pixels.resize(static_cast<std::size_t>(size) * size);
   for (int y = 0; y < canvas; ++y)
   {
      for (int x = 0; x < canvas; ++x)
      {
         const auto i = static_cast<std::size_t>(y) * canvas + x;
         if (to_any[i] <= line_squared)
         {
            ++result.pixels[static_cast<std::size_t>(y / scale) * size + x / scale][colourAt(i)];
         }
      }
   }
   return result;
}

Pixels paint(const Coverage& coverage, const Style& style)
{
   std::array<glm::vec3, Coverage::colour_count> colours;
   colours[line_colour] = style.line;
   std::ranges::copy(style.light, colours.begin() + light_colours);
   std::ranges::copy(style.colour, colours.begin() + coloured_colours);
   Pixels pixels{coverage.size, coverage.size, std::vector<std::uint8_t>(coverage.pixels.size() * 4)};
   for (std::size_t i = 0; i < coverage.pixels.size(); ++i)
   {
      glm::vec3 sum{0.0f};
      int covered = 0;
      for (std::size_t c = 0; c < colours.size(); ++c)
      {
         const int count = coverage.pixels[i][c];
         sum += static_cast<float>(count) * colours[c];
         covered += count;
      }
      if (covered > 0)
      {
         const auto colour = sum / static_cast<float>(covered);
         auto* pixel = &pixels.rgba[i * 4];
         pixel[0] = static_cast<std::uint8_t>(std::lround(colour.r));
         pixel[1] = static_cast<std::uint8_t>(std::lround(colour.g));
         pixel[2] = static_cast<std::uint8_t>(std::lround(colour.b));
         pixel[3] = static_cast<std::uint8_t>(std::lround(255.0f * static_cast<float>(covered) / static_cast<float>(coverage.samples)));
      }
   }
   return pixels;
}

std::vector<Style> readStyles(std::string_view json)
{
   const auto tones = [](const nlohmann::json& list)
   { return std::array<glm::vec3, 3>{colourFrom(list.at(0)), colourFrom(list.at(1)), colourFrom(list.at(2))}; };
   std::vector<Style> styles;
   const auto data = nlohmann::json::parse(json);
   for (const auto& style : data.at("styles"))
   {
      styles.push_back(
         {style.at("name").get<std::string>(), tones(style.at("light")), tones(style.at("colour")), colourFrom(style.at("line"))}
      );
   }
   return styles;
}
}  // namespace iconpicture
