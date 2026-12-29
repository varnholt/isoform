#include "core/textoutline.h"

#include <algorithm>
#include <glm/gtc/constants.hpp>
#include <glm/mat2x2.hpp>
#include <glm/trigonometric.hpp>
#include <iterator>
#include <sstream>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>
#include <numbers>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

extern const unsigned char textFont[];
extern const std::size_t textFont_size;

namespace
{
constexpr float line_spacing = 1.45f;                         // capital heights from one baseline to the next
constexpr float max_turn = std::numbers::pi_v<float> / 8.0f;  // a curve turning more is split into more arcs
constexpr int max_arcs_per_curve = 8;
constexpr float tiny_length = 1e-6f;
constexpr char32_t replacement = U'?';

const stbtt_fontinfo* font()
{
   static const stbtt_fontinfo info = []
   {
      stbtt_fontinfo result{};
      stbtt_InitFont(&result, textFont, stbtt_GetFontOffsetForIndex(textFont, 0));
      return result;
   }();
   return &info;
}

/// \brief the code points of UTF-8 text; broken sequences become '?'.
std::u32string decode(const std::string& text)
{
   std::u32string result;
   for (std::size_t i = 0; i < text.size();)
   {
      const auto lead = static_cast<unsigned char>(text[i]);
      const int extra = (lead < 0x80) ? 0 : ((lead >> 5) == 0x6) ? 1 : ((lead >> 4) == 0xe) ? 2 : ((lead >> 3) == 0x1e) ? 3 : -1;
      if ((extra < 0) || (i + static_cast<std::size_t>(extra) >= text.size()))
      {
         result.push_back(replacement);
         ++i;
         continue;
      }
      char32_t code = (extra == 0) ? lead : (lead & (0x3f >> extra));
      for (int k = 1; k <= extra; ++k)
      {
         code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3f);
      }
      result.push_back(code);
      i += static_cast<std::size_t>(extra) + 1;
   }
   return result;
}

/// \brief a curve from a through controls to b, as arcs that leave each part along the curve's own tangent.
void addCurve(std::vector<outlinecurve::Piece>& result, const std::vector<glm::vec2>& control)
{
   const auto at = [&](float t)
   {
      const float u = 1.0f - t;
      return (control.size() == 3)
                ? u * u * control[0] + 2.0f * u * t * control[1] + t * t * control[2]
                : u * u * u * control[0] + 3.0f * u * u * t * control[1] + 3.0f * u * t * t * control[2] + t * t * t * control[3];
   };
   const auto direction = [&](float t)
   {
      const float u = 1.0f - t;
      const glm::vec2 d =
         (control.size() == 3)
            ? 2.0f * (u * (control[1] - control[0]) + t * (control[2] - control[1]))
            : 3.0f * (u * u * (control[1] - control[0]) + 2.0f * u * t * (control[2] - control[1]) + t * t * (control[3] - control[2]));
      return d;
   };
   // how far the control polygon turns bounds how far the curve turns
   float turn = 0.0f;
   for (std::size_t i = 0; i + 2 < control.size(); ++i)
   {
      const glm::vec2 e0 = control[i + 1] - control[i];
      const glm::vec2 e1 = control[i + 2] - control[i + 1];
      if ((glm::length(e0) > tiny_length) && (glm::length(e1) > tiny_length))
      {
         turn += std::acos(std::clamp(glm::dot(glm::normalize(e0), glm::normalize(e1)), -1.0f, 1.0f));
      }
   }
   const int arcs = std::clamp(static_cast<int>(std::ceil(turn / max_turn)), 1, max_arcs_per_curve);
   for (int i = 0; i < arcs; ++i)
   {
      const float t0 = static_cast<float>(i) / arcs;
      const glm::vec2 start = at(t0);
      const glm::vec2 end = at(static_cast<float>(i + 1) / arcs);
      glm::vec2 tangent = direction(t0);
      if (glm::length(tangent) < tiny_length)
      {
         tangent = end - start;
      }
      if ((glm::length(tangent) < tiny_length) || (glm::distance(start, end) < tiny_length))
      {
         continue;
      }
      result.push_back({start, glm::normalize(tangent), end, 0});
   }
}

void addLine(std::vector<outlinecurve::Piece>& result, const glm::vec2& a, const glm::vec2& b)
{
   if (glm::distance(a, b) >= tiny_length)
   {
      result.push_back({a, glm::normalize(b - a), b, 0});
   }
}

/// \brief appends the outline of one glyph, placed at origin and scaled from font units.
void addGlyph(std::vector<outlinecurve::Piece>& result, int glyph, const glm::vec2& origin, float scale)
{
   stbtt_vertex* vertices = nullptr;
   const int count = stbtt_GetGlyphShape(font(), glyph, &vertices);
   glm::vec2 pen{0.0f};
   glm::vec2 contour_start{0.0f};
   const auto place = [&](float x, float y) { return origin + scale * glm::vec2(x, y); };
   for (int i = 0; i < count; ++i)
   {
      const stbtt_vertex& v = vertices[i];
      const glm::vec2 to = place(v.x, v.y);
      switch (v.type)
      {
         case STBTT_vmove:
            addLine(result, pen, contour_start);  // close the previous contour
            contour_start = to;
            break;
         case STBTT_vline:
            addLine(result, pen, to);
            break;
         case STBTT_vcurve:
            addCurve(result, {pen, place(v.cx, v.cy), to});
            break;
         case STBTT_vcubic:
            addCurve(result, {pen, place(v.cx, v.cy), place(v.cx1, v.cy1), to});
            break;
         default:
            break;
      }
      pen = to;
   }
   if (count > 0)
   {
      addLine(result, pen, contour_start);
   }
   stbtt_FreeShape(font(), vertices);
}
}  // namespace

namespace textoutline
{
std::vector<outlinecurve::Piece> pieces(const std::string& text, float spacing, Alignment alignment)
{
   const stbtt_fontinfo* info = font();
   int x0 = 0, y0 = 0, x1 = 0, cap_top = 0;
   const int cap_glyph = stbtt_FindGlyphIndex(info, 'H');
   stbtt_GetGlyphBox(info, cap_glyph, &x0, &y0, &x1, &cap_top);
   const float scale = 1.0f / static_cast<float>(std::max(cap_top, 1));

   std::vector<outlinecurve::Piece> result;
   const auto codes = decode(text);
   std::size_t line_start = 0;
   float baseline = -0.5f;
   while (line_start <= codes.size())
   {
      const auto line_end = std::min(codes.find(U'\n', line_start), codes.size());
      // lay the line out from x = 0, then shift it for the alignment
      const auto first_piece = result.size();
      float x = 0.0f;
      int previous = 0;
      for (auto i = line_start; i < line_end; ++i)
      {
         int glyph = stbtt_FindGlyphIndex(info, static_cast<int>(codes[i]));
         if (glyph == 0)
         {
            glyph = stbtt_FindGlyphIndex(info, static_cast<int>(replacement));
         }
         if (previous != 0)
         {
            x += scale * static_cast<float>(stbtt_GetGlyphKernAdvance(info, previous, glyph)) + spacing;
         }
         addGlyph(result, glyph, {x, baseline}, scale);
         int advance = 0, bearing = 0;
         stbtt_GetGlyphHMetrics(info, glyph, &advance, &bearing);
         x += scale * static_cast<float>(advance);
         previous = glyph;
      }
      const float shift = (alignment == Alignment::Left) ? 0.0f : ((alignment == Alignment::Centre) ? -0.5f * x : -x);
      for (auto k = first_piece; k < result.size(); ++k)
      {
         result[k].start.x += shift;
         result[k].end.x += shift;
      }
      line_start = line_end + 1;
      baseline -= line_spacing;
   }
   return result;
}

std::vector<outlinecurve::Piece> piecesRound(const std::string& text, float spacing, const Circle& circle)
{
   std::istringstream stream(text);
   const std::vector<std::string> words{std::istream_iterator<std::string>(stream), {}};
   constexpr float full_turn = 360.0f;
   // on a full circle the last word stands one step before the first one, on a part of it at the end
   const std::size_t steps = (circle.sweep_degrees >= full_turn) ? words.size() : (std::max<std::size_t>(words.size(), 2) - 1);
   std::vector<outlinecurve::Piece> result;
   for (std::size_t i = 0; i < words.size(); ++i)
   {
      const float angle = glm::radians(circle.start_degrees + circle.sweep_degrees * static_cast<float>(i) / static_cast<float>(steps));
      const glm::vec2 middle = circle.radius * glm::vec2(std::sin(angle), std::cos(angle));
      constexpr float level = 1e-3f;  // a word beside the centre is not in the lower half
      const bool turned_over = (circle.facing == Facing::Readable) && (std::cos(angle) < -level);
      const float turn = (circle.facing == Facing::Upright) ? 0.0f : (turned_over ? (glm::pi<float>() - angle) : -angle);
      const glm::mat2 rotation(std::cos(turn), std::sin(turn), -std::sin(turn), std::cos(turn));
      for (auto piece : pieces(words[i], spacing, Alignment::Centre))
      {
         piece.start = rotation * piece.start + middle;
         piece.end = rotation * piece.end + middle;
         piece.tangent = rotation * piece.tangent;
         result.push_back(piece);
      }
   }
   return result;
}
}  // namespace textoutline
