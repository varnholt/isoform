#ifndef ICONSET_H
#define ICONSET_H

#include <imgui.h>

#include <span>
#include <string_view>

#include "editor/appearance.h"

/// \brief the icons made in Isoform (resources/icons), shown in place of the Font Awesome glyphs.
///
/// They are coloured glyphs of the text fonts, so labels and buttons use them like any other character. Code keeps
/// writing the ICON_FA_ names. Shapes and modifiers have an icon each, which those names cannot tell apart; they get
/// their character from shape() and modifier(). With the style "Plain" all of them show Font Awesome's glyphs.
namespace iconset
{
/// \brief returns the icon of a primitive type, or nullptr when it has none of its own.
const char* shape(std::string_view type_id);

/// \brief returns the icon a node file names with @icon, or nullptr when there is none of that name.
const char* modifier(std::string_view icon_name);

/// \brief returns the icon of a group of primitives such as "Standard Primitives", or nullptr when it has none.
const char* category(std::string_view name);

/// \brief a font that shows the icons, and how large it wants them.
struct Target
{
   ImFont* font = nullptr;
   float pixels = 16.0f;
};

/// \brief builds the font atlas with the icons of a style in it. Call once all fonts were added.
void build(ImFontAtlas& atlas, IconStyle style, std::span<const Target> targets, float scale);
}  // namespace iconset

#endif  // ICONSET_H
