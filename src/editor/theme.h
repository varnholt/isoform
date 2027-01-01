#ifndef THEME_H
#define THEME_H

#include <imgui.h>

#include "editor/appearance.h"
#include "gpu/viewportcolors.h"

/// \brief the editor's look: the colours of the chosen theme, spacing, rounding and fonts, shared by every panel.
namespace theme
{
/// \brief every colour of the interface. Panels take their colours from here, never from literals, so the dark and
/// the light theme both reach every panel.
struct Colors
{
   // Surfaces, from the window behind the panels to the raised popups and the input fields.
   ImVec4 app_background;
   ImVec4 panel_background;
   ImVec4 raised_background;
   ImVec4 field_background;
   ImVec4 field_hovered;
   ImVec4 field_active;
   ImVec4 border;

   ImVec4 text;
   ImVec4 text_dim;
   ImVec4 text_faint;
   ImVec4 text_on_fill;  //!< text on a strong colour fill, such as the error banner

   // The accent colour for selection and active tools.
   ImVec4 accent;
   ImVec4 accent_hovered;
   ImVec4 accent_active;
   ImVec4 accent_soft;

   // Boolean operations always use these colours: add green, subtract red, intersect blue.
   ImVec4 op_add;
   ImVec4 op_subtract;
   ImVec4 op_intersect;

   ImVec4 warning;
   ImVec4 danger;
   ImVec4 success;

   ImVec4 badge_symbol;  //!< the +, - and x on the boolean badges
   ImVec4 tint;          //!< hover highlights and scroll bars lay this over a surface at a low opacity
   ImVec4 check_mark;
   ImVec4 overlay_button;  //!< buttons that float over the viewport
   ImVec4 modal_dim;       //!< laid over the editor behind a modal dialog

   ViewportColors viewport;  //!< the viewport's backdrop and grid
};

/// \brief returns the colours of the theme in use.
const Colors& colors();

/// \brief returns true while the light theme is in use (chosen, or followed from the system).
bool isLight();

/// \brief returns the icon style in use.
IconStyle iconStyle();

/// \brief returns the accent colour a choice stands for, as the menu shows it.
ImVec4 accentColor(AccentColor accent);

// Base sizes in pixels at 100 % display scale.
constexpr float font_size = 15.0f;
constexpr float icon_size = 13.5f;
constexpr float title_font_size = 19.0f;
constexpr float large_icon_size = 20.0f;
// the icons made in Isoform fill their square, so they are a little larger than Font Awesome's
constexpr float picture_icon_size = 16.0f;
constexpr float title_picture_icon_size = 20.0f;
constexpr float large_picture_icon_size = 28.0f;

/// \brief brings colours, sizes and fonts in line with the appearance and the display scale (1.0 = 96 dpi), and
/// with the system's preference when the appearance follows it. Call before each frame: it does nothing while
/// nothing changed, and asks the system at most every few seconds.
/// \return true when the fonts were rebuilt, so the renderer must upload them again
bool update(const Appearance& appearance, float display_scale);

/// \brief returns the scale everything is drawn at: the display scale times the chosen interface size.
float scale();

/// \brief returns a size in pixels at the current display scale.
inline float px(float size)
{
   return size * scale();
}

/// \brief returns the colour for an icon that stands for something switched off. The icons made in Isoform keep their
/// own colours, so for them it is also see-through.
ImVec4 offIcon(const ImVec4& color);

/// \brief returns the semibold text font.
ImFont* boldFont();

/// \brief returns the larger semibold font for headings.
ImFont* titleFont();

/// \brief returns the font with only the icons, larger than in text, for tiles and marks in the viewport.
ImFont* largeIconFont();

/// \brief returns the fixed-width font for code.
ImFont* codeFont();

/// \brief packs a colour with an extra alpha factor.
ImU32 color(const ImVec4& c, float alpha = 1.0f);
}  // namespace theme

#endif  // THEME_H
