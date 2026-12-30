#include "core/cameraguides.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/vec4.hpp>
#include <limits>
#include <map>
#include <sstream>
#include <string_view>

namespace
{
using cameraguides::Stroke;

constexpr std::array<const char*, picture_corner_count> corner_names{"lower-left", "lower-right", "upper-left", "upper-right"};
constexpr std::array<const char*, 3> reference_names{"none", "bar", "hand"};
constexpr std::array<const char*, 3> horizon_names{"upper", "lower", "keep"};
constexpr std::string_view spiral_prefix = "spiral-";

constexpr int spiral_quarter_turns = 10;  // the last ones are smaller than a pixel
constexpr int points_per_quarter_turn = 24;

constexpr float margin = 0.03f;  // between a size reference and the picture's edge, as a share of the picture
constexpr float label_height = 0.032f;
constexpr float label_gap = 0.012f;
constexpr float bar_width_share = 0.12f;  // of the bar's height
constexpr float highest_bar = 0.75f;      // of the picture's height; a bar that is taller or lower steps to another size
constexpr float lowest_bar = 0.08f;
constexpr int bar_divisions = 10;

// the enumerator whose name stands at the same place in the list
template <typename Enum, std::size_t Count>
std::optional<Enum> fromName(const std::array<const char*, Count>& names, std::string_view name)
{
   const auto found = std::ranges::find(names, name);
   if (found == names.end())
   {
      return std::nullopt;
   }
   return static_cast<Enum>(found - names.begin());
}

bool isRight(PictureCorner corner)
{
   return (corner == PictureCorner::LowerRight) || (corner == PictureCorner::UpperRight);
}

bool isLower(PictureCorner corner)
{
   return (corner == PictureCorner::LowerLeft) || (corner == PictureCorner::LowerRight);
}

void addCross(std::vector<Stroke>& strokes, float share)
{
   for (const float at : {share, 1.0f - share})
   {
      strokes.push_back({{at, 0.0f}, {at, 1.0f}});
      strokes.push_back({{0.0f, at}, {1.0f, at}});
   }
}

// Quarter circles through ever smaller squares of a golden rectangle, stretched to the picture. Built winding into the
// lower right corner and mirrored for the others.
Stroke goldenSpiral(PictureCorner corner)
{
   Stroke spiral;
   glm::vec2 center{1.0f, 1.0f};
   glm::vec2 start{0.0f, 1.0f};
   for (int quarter = 0; quarter < spiral_quarter_turns; ++quarter)
   {
      const glm::vec2 from = start - center;
      const glm::vec2 to{-from.y, from.x};
      for (int step = 0; step <= points_per_quarter_turn; ++step)
      {
         const float angle = glm::half_pi<float>() * static_cast<float>(step) / static_cast<float>(points_per_quarter_turn);
         spiral.push_back(center + from * std::cos(angle) + to * std::sin(angle));
      }
      start = center + to;
      center = start - to * cameraguides::golden_share;
   }
   for (glm::vec2& point : spiral)
   {
      point.x *= cameraguides::golden_share;
      point.x = isRight(corner) ? point.x : (1.0f - point.x);
      point.y = isLower(corner) ? point.y : (1.0f - point.y);
   }
   return spiral;
}

// letters and digits as lines in a box 1 high, y up
struct Glyph
{
   float width = 0.0f;
   std::vector<Stroke> strokes;
};

const Glyph& glyph(char letter)
{
   static const std::map<char, Glyph> glyphs{
      {'0',
       {0.6f,
        {{{0.1f, 0.2f}, {0.1f, 0.8f}, {0.2f, 1.0f}, {0.4f, 1.0f}, {0.5f, 0.8f}, {0.5f, 0.2f}, {0.4f, 0.0f}, {0.2f, 0.0f}, {0.1f, 0.2f}}}}},
      {'1', {0.6f, {{{0.15f, 0.75f}, {0.35f, 1.0f}, {0.35f, 0.0f}}}}},
      {'8',
       {0.6f,
        {{{0.2f, 0.53f},
          {0.1f, 0.7f},
          {0.1f, 0.85f},
          {0.2f, 1.0f},
          {0.4f, 1.0f},
          {0.5f, 0.85f},
          {0.5f, 0.7f},
          {0.4f, 0.53f},
          {0.2f, 0.53f},
          {0.1f, 0.35f},
          {0.1f, 0.15f},
          {0.2f, 0.0f},
          {0.4f, 0.0f},
          {0.5f, 0.15f},
          {0.5f, 0.35f},
          {0.4f, 0.53f}}}}},
      {'c',
       {0.55f, {{{0.48f, 0.55f}, {0.38f, 0.65f}, {0.2f, 0.65f}, {0.1f, 0.5f}, {0.1f, 0.15f}, {0.2f, 0.0f}, {0.38f, 0.0f}, {0.48f, 0.1f}}}}},
      {'m',
       {0.85f,
        {{{0.1f, 0.0f}, {0.1f, 0.65f}},
         {{0.1f, 0.5f}, {0.25f, 0.65f}, {0.35f, 0.65f}, {0.43f, 0.5f}, {0.43f, 0.0f}},
         {{0.43f, 0.5f}, {0.57f, 0.65f}, {0.67f, 0.65f}, {0.75f, 0.5f}, {0.75f, 0.0f}}}}},
      {' ', {0.3f, {}}},
   };
   return glyphs.at(letter);
}

float textWidth(std::string_view text)
{
   float width = 0.0f;
   for (const char letter : text)
   {
      width += glyph(letter).width;
   }
   return width;
}

/// lines in millimetres, y up, standing on y = 0 with their left edge at x = 0
struct Shape
{
   std::vector<Stroke> strokes;
   glm::vec2 size{0.0f};
   std::string label;
};

Shape bar(float height_mm, const char* label)
{
   const float width = bar_width_share * height_mm;
   Shape shape{{{{0.0f, 0.0f}, {width, 0.0f}, {width, height_mm}, {0.0f, height_mm}, {0.0f, 0.0f}}}, {width, height_mm}, label};
   for (int i = 1; i < bar_divisions; ++i)
   {
      const float y = height_mm * static_cast<float>(i) / static_cast<float>(bar_divisions);
      const float tick = (2 * i == bar_divisions) ? width : (0.5f * width);
      shape.strokes.push_back({{0.0f, y}, {tick, y}});
   }
   return shape;
}

// the open right hand of an adult seen from the palm, 180 mm from the wrist to the middle finger's tip
Shape hand()
{
   struct Finger
   {
      glm::vec2 tip;  // centre of the round fingertip
      float radius;
      glm::vec2 base;   // where its left side starts
      glm::vec2 after;  // where its right side ends
   };
   constexpr std::array<Finger, 5> fingers{{
      {{9.0f, 96.0f}, 9.5f, {27.0f, 46.0f}, {40.0f, 74.0f}},
      {{43.0f, 160.0f}, 8.5f, {41.0f, 100.0f}, {60.0f, 103.0f}},
      {{68.0f, 171.5f}, 8.5f, {60.0f, 103.0f}, {79.0f, 103.0f}},
      {{92.0f, 162.0f}, 8.0f, {79.0f, 103.0f}, {97.0f, 97.0f}},
      {{115.0f, 138.0f}, 7.0f, {97.0f, 97.0f}, {113.0f, 84.0f}},
   }};
   constexpr int tip_steps = 10;
   Stroke outline{{44.0f, 0.0f}, {39.0f, 22.0f}};
   for (const Finger& finger : fingers)
   {
      outline.push_back(finger.base);
      const glm::vec2 along = glm::normalize(finger.tip - 0.5f * (finger.base + finger.after));
      const glm::vec2 left{-along.y, along.x};
      for (int step = 0; step <= tip_steps; ++step)
      {
         const float angle = glm::pi<float>() * static_cast<float>(step) / static_cast<float>(tip_steps);
         outline.push_back(finger.tip + finger.radius * (left * std::cos(angle) + along * std::sin(angle)));
      }
      outline.push_back(finger.after);
   }
   outline.insert(outline.end(), {{109.0f, 48.0f}, {98.0f, 22.0f}, {95.0f, 0.0f}, {44.0f, 0.0f}});
   return {{outline}, {122.0f, 180.0f}, "18 cm"};
}

// the bar of 1 m when it suits a picture this many millimetres high, else the largest one that fits
Shape suitableBar(float picture_height_mm)
{
   struct Length
   {
      float mm;
      const char* label;
   };
   constexpr Length metre{1000.0f, "1 m"};
   constexpr std::array<Length, 6> lengths{
      {{100000.0f, "100 m"}, {10000.0f, "10 m"}, metre, {100.0f, "10 cm"}, {10.0f, "1 cm"}, {1.0f, "1 mm"}}
   };
   const auto share = [&](const Length& length) { return length.mm / picture_height_mm; };
   if ((share(metre) >= lowest_bar) && (share(metre) <= highest_bar))
   {
      return bar(metre.mm, metre.label);
   }
   const auto fitting = std::ranges::find_if(lengths, [&](const Length& length) { return share(length) <= highest_bar; });
   const Length& chosen = (fitting != lengths.end()) ? *fitting : lengths.back();
   return bar(chosen.mm, chosen.label);
}

/// where the subject shows in the picture
struct Seen
{
   float right = 0.0f;
   float bottom = 1.0f;
};

Seen seenIn(const glm::mat4& to_clip, const Bounds& subject)
{
   Seen seen{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec4 clip = to_clip * glm::vec4(
                                          ((corner & 1) != 0) ? subject.max.x : subject.min.x,
                                          ((corner & 2) != 0) ? subject.max.y : subject.min.y,
                                          ((corner & 4) != 0) ? subject.max.z : subject.min.z,
                                          1.0f
                                       );
      if (clip.w <= 0.0f)
      {
         return {0.0f, 1.0f};  // it surrounds the camera: the reference stands at the lower left
      }
      seen.right = std::max(seen.right, 0.5f + 0.5f * clip.x / clip.w);
      seen.bottom = std::max(seen.bottom, 0.5f - 0.5f * clip.y / clip.w);
   }
   return seen;
}

float distanceToSegment(const glm::vec2& point, const glm::vec2& a, const glm::vec2& b)
{
   const glm::vec2 along = b - a;
   const float length_squared = glm::dot(along, along);
   const float share = (length_squared > 0.0f) ? glm::clamp(glm::dot(point - a, along) / length_squared, 0.0f, 1.0f) : 0.0f;
   return glm::distance(point, a + along * share);
}

// how much of each pixel lines of this width cover, 0..1
std::vector<float> lineCoverage(const glm::ivec2& size, const std::vector<Stroke>& strokes, float half_width)
{
   std::vector<float> coverage(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y), 0.0f);
   const glm::vec2 scale(size);
   const float reach = half_width + 1.0f;
   for (const Stroke& stroke : strokes)
   {
      for (std::size_t i = 1; i < stroke.size(); ++i)
      {
         const glm::vec2 a = stroke[i - 1] * scale;
         const glm::vec2 b = stroke[i] * scale;
         const glm::ivec2 first = glm::ivec2(glm::clamp(glm::floor(glm::min(a, b) - reach), glm::vec2(0.0f), scale));
         const glm::ivec2 last = glm::ivec2(glm::clamp(glm::ceil(glm::max(a, b) + reach), glm::vec2(0.0f), scale));
         for (int y = first.y; y < last.y; ++y)
         {
            for (int x = first.x; x < last.x; ++x)
            {
               const float distance = distanceToSegment({static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f}, a, b);
               float& covered = coverage[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.x) + static_cast<std::size_t>(x)];
               covered = std::max(covered, glm::clamp(half_width + 0.5f - distance, 0.0f, 1.0f));
            }
         }
      }
   }
   return coverage;
}
}  // namespace

bool CameraGuides::any() const
{
   return golden_ratio || thirds || (size_reference != SizeReference::None) || (std::ranges::find(spirals, true) != spirals.end());
}

namespace cameraguides
{
const char* cornerName(PictureCorner corner)
{
   return corner_names.at(static_cast<std::size_t>(corner));
}

std::optional<PictureCorner> cornerFromName(const std::string& name)
{
   return fromName<PictureCorner>(corner_names, name);
}

const char* horizonName(HorizonLine line)
{
   return horizon_names.at(static_cast<std::size_t>(line));
}

std::optional<HorizonLine> horizonFromName(const std::string& name)
{
   return fromName<HorizonLine>(horizon_names, name);
}

std::optional<float> horizonAt(HorizonLine line)
{
   if (line == HorizonLine::Keep)
   {
      return std::nullopt;
   }
   return (line == HorizonLine::Lower) ? golden_share : (1.0f - golden_share);
}

glm::vec2 crossingAt(PictureCorner corner)
{
   return {isRight(corner) ? golden_share : (1.0f - golden_share), isLower(corner) ? golden_share : (1.0f - golden_share)};
}

std::optional<CameraGuides> linesFromText(const std::string& names)
{
   CameraGuides guides;
   std::stringstream stream(names);
   for (std::string name; std::getline(stream, name, ',');)
   {
      if (name == "golden")
      {
         guides.golden_ratio = true;
      }
      else if (name == "thirds")
      {
         guides.thirds = true;
      }
      else if (name == "spiral")
      {
         guides.spirals.fill(true);
      }
      else if (const auto corner = name.starts_with(spiral_prefix) ? cornerFromName(name.substr(spiral_prefix.size())) : std::nullopt)
      {
         guides.spirals.at(static_cast<std::size_t>(*corner)) = true;
      }
      else
      {
         return std::nullopt;
      }
   }
   return guides;
}

std::string linesToText(const CameraGuides& guides)
{
   std::string names;
   const auto add = [&](const std::string& name) { names += (names.empty() ? "" : ",") + name; };
   if (guides.golden_ratio)
   {
      add("golden");
   }
   if (guides.thirds)
   {
      add("thirds");
   }
   for (std::size_t corner = 0; corner < picture_corner_count; ++corner)
   {
      if (guides.spirals.at(corner))
      {
         add(std::string(spiral_prefix) + corner_names.at(corner));
      }
   }
   return names;
}

const char* sizeReferenceName(SizeReference reference)
{
   return reference_names.at(static_cast<std::size_t>(reference));
}

std::optional<SizeReference> sizeReferenceFromName(const std::string& name)
{
   return fromName<SizeReference>(reference_names, name);
}

std::vector<Stroke> compositionLines(const CameraGuides& guides)
{
   std::vector<Stroke> strokes;
   if (guides.golden_ratio)
   {
      addCross(strokes, golden_share);
   }
   if (guides.thirds)
   {
      addCross(strokes, 1.0f / 3.0f);
   }
   for (std::size_t corner = 0; corner < picture_corner_count; ++corner)
   {
      if (guides.spirals.at(corner))
      {
         strokes.push_back(goldenSpiral(static_cast<PictureCorner>(corner)));
      }
   }
   return strokes;
}

std::vector<Stroke> sizeReferenceLines(SizeReference reference, const PictureView& view, const Bounds& subject)
{
   const glm::mat4 to_clip = view.projection * view.view;
   const float w = (to_clip * glm::vec4(0.5f * (subject.min + subject.max), 1.0f)).w;
   if ((reference == SizeReference::None) || (w <= 0.0f))
   {
      return {};
   }
   // how much of the picture's width and height one millimetre takes at the subject's distance
   const glm::vec2 per_mm = 0.5f * glm::vec2(view.projection[0][0], view.projection[1][1]) / w;
   const Shape shape = (reference == SizeReference::Hand) ? hand() : suitableBar(1.0f / per_mm.y);
   const glm::vec2 size = shape.size * per_mm;
   const float label_width = textWidth(shape.label) * label_height / view.aspect;

   const Seen seen = seenIn(to_clip, subject);
   const float rightmost = std::max(1.0f - margin - std::max(size.x, label_width), margin);
   const float highest = std::min(margin + label_height + label_gap + size.y, 1.0f - margin);
   const glm::vec2 foot{glm::clamp(seen.right + margin, margin, rightmost), glm::clamp(seen.bottom, highest, 1.0f - margin)};

   std::vector<Stroke> strokes;
   for (Stroke stroke : shape.strokes)
   {
      for (glm::vec2& point : stroke)
      {
         point = foot + glm::vec2(point.x, -point.y) * per_mm;
      }
      strokes.push_back(std::move(stroke));
   }
   // a hand that is taller than the picture keeps its label in sight
   glm::vec2 pen{foot.x, std::max(foot.y - size.y - label_gap, margin + label_height)};
   const glm::vec2 letter_scale{label_height / view.aspect, -label_height};
   for (const char letter : shape.label)
   {
      const Glyph& drawn = glyph(letter);
      for (Stroke stroke : drawn.strokes)
      {
         for (glm::vec2& point : stroke)
         {
            point = pen + point * letter_scale;
         }
         strokes.push_back(std::move(stroke));
      }
      pen.x += drawn.width * letter_scale.x;
   }
   return strokes;
}

void drawInto(std::span<std::uint8_t> pixels, const glm::ivec2& size, const std::vector<Stroke>& strokes)
{
   constexpr std::size_t rgba_channels = 4;
   constexpr float line_share = 1.0f / 900.0f;  // of the picture's longer side
   constexpr float rim_pixels = 1.0f;
   constexpr float rim_opacity = 0.55f;
   constexpr float line_opacity = 0.9f;
   constexpr float brightest = 255.0f;
   const float half_width = std::max(0.5f * line_share * static_cast<float>(std::max(size.x, size.y)), 0.5f);
   const std::vector<float> rim = lineCoverage(size, strokes, half_width + rim_pixels);
   const std::vector<float> line = lineCoverage(size, strokes, half_width);
   for (std::size_t i = 0; i < line.size(); ++i)
   {
      for (std::size_t channel = 0; channel < rgba_channels - 1; ++channel)
      {
         std::uint8_t& value = pixels[i * rgba_channels + channel];
         const float rimmed = static_cast<float>(value) * (1.0f - rim_opacity * rim[i]);
         value = static_cast<std::uint8_t>(std::lround(glm::mix(rimmed, brightest, line_opacity * line[i])));
      }
   }
}
}  // namespace cameraguides
