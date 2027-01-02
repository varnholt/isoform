#include "editor/tilepicture.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

#include "core/embeddedfiles.h"
#include "editor/theme.h"
#include "gpu/gl.h"

namespace
{
glm::vec3 mixed(const ImVec4& from, const ImVec4& to, float share)
{
   return 255.0f * glm::vec3(from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share, from.z + (to.z - from.z) * share);
}

/// \brief the style "Plain" has no colours of its own: greys of the theme, as its flat symbols have.
iconpicture::Style plainStyle()
{
   const auto& colors = theme::colors();
   const auto& back = colors.raised_background;
   const auto& text = colors.text;
   // the lit side is the lightest grey in both themes
   if (theme::isLight())
   {
      return {
         "Plain",
         {mixed(back, text, 0.02f), mixed(back, text, 0.12f), mixed(back, text, 0.26f)},
         {mixed(back, text, 0.30f), mixed(back, text, 0.45f), mixed(back, text, 0.62f)},
         mixed(back, text, 0.95f)
      };
   }
   return {
      "Plain",
      {mixed(back, text, 1.0f), mixed(back, text, 0.84f), mixed(back, text, 0.66f)},
      {mixed(back, text, 0.72f), mixed(back, text, 0.50f), mixed(back, text, 0.32f)},
      mixed(back, {0, 0, 0, 1}, 0.6f)
   };
}

iconpicture::Style styleInUse()
{
   static const std::vector<iconpicture::Style> styles = iconpicture::readStyles(embeddedText("resources/icons/styles.json"));
   const auto found =
      std::ranges::find(styles, iconStyleName(theme::iconStyle()), [](const auto& style) { return std::string_view(style.name); });
   return (found != styles.end()) ? *found : plainStyle();
}
}  // namespace

TilePicture::~TilePicture()
{
   clear();
}

TilePicture::TilePicture(TilePicture&& other) noexcept
{
   *this = std::move(other);
}

TilePicture& TilePicture::operator=(TilePicture&& other) noexcept
{
   std::swap(_picture, other._picture);
   std::swap(_coverage, other._coverage);
   std::swap(_style, other._style);
   std::swap(_texture, other._texture);
   std::swap(_texture_size, other._texture_size);
   std::swap(_changed, other._changed);
   return *this;
}

void TilePicture::set(iconpicture::Picture picture)
{
   _picture = std::move(picture);
   _changed = true;
}

void TilePicture::clear()
{
   if (_texture != 0)
   {
      glDeleteTextures(1, &_texture);
      _texture = 0;
   }
   _texture_size = 0;
   _picture = {};
   _coverage = {};
}

bool TilePicture::isEmpty() const
{
   return _picture.size == 0;
}

bool TilePicture::draw(ImDrawList* target, const ImVec2& min, float side, bool may_refine)
{
   constexpr int smallest = 8;
   const int size = std::max(smallest, static_cast<int>(std::lround(side)));
   if (isEmpty())
   {
      return true;
   }
   const bool cover = _changed || (_coverage.size == 0) || (may_refine && (_coverage.size != size));
   if (cover)
   {
      _coverage = iconpicture::cover(_picture, size);
      _changed = false;
   }
   if (auto style = styleInUse(); cover || (style != _style))
   {
      _style = std::move(style);
      const auto pixels = iconpicture::paint(_coverage, _style);
      if (_texture_size != pixels.width)
      {
         glDeleteTextures(1, &_texture);
         glCreateTextures(GL_TEXTURE_2D, 1, &_texture);
         glTextureStorage2D(_texture, 1, GL_RGBA8, pixels.width, pixels.height);
         glTextureParameteri(_texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
         glTextureParameteri(_texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
         glTextureParameteri(_texture, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
         glTextureParameteri(_texture, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
         _texture_size = pixels.width;
      }
      glTextureSubImage2D(_texture, 0, 0, 0, pixels.width, pixels.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.rgba.data());
   }
   // on whole pixels, so nothing is blurred
   const ImVec2 corner{std::round(min.x), std::round(min.y)};
   const auto shown = static_cast<float>(size);
   target->AddImage(static_cast<ImTextureID>(_texture), corner, {corner.x + shown, corner.y + shown});
   return _coverage.size == size;
}
