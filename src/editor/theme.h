#ifndef THEME_H
#define THEME_H

#include <imgui.h>

/// \brief the editor's look: one dark palette, spacing, rounding and fonts, shared by every panel.
namespace theme
{
// Surfaces, darkest to lightest.
constexpr ImVec4 app_background{0.082f, 0.086f, 0.098f, 1.0f};
constexpr ImVec4 panel_background{0.118f, 0.122f, 0.137f, 1.0f};
constexpr ImVec4 raised_background{0.145f, 0.149f, 0.169f, 1.0f};
constexpr ImVec4 field_background{0.192f, 0.196f, 0.224f, 1.0f};
constexpr ImVec4 field_hovered{0.227f, 0.231f, 0.263f, 1.0f};
constexpr ImVec4 field_active{0.259f, 0.263f, 0.302f, 1.0f};
constexpr ImVec4 border{0.216f, 0.220f, 0.247f, 1.0f};

constexpr ImVec4 text{0.910f, 0.914f, 0.929f, 1.0f};
constexpr ImVec4 text_dim{0.580f, 0.592f, 0.635f, 1.0f};
constexpr ImVec4 text_faint{0.420f, 0.427f, 0.467f, 1.0f};

// The accent colour for selection and active tools.
constexpr ImVec4 accent{0.302f, 0.553f, 0.965f, 1.0f};
constexpr ImVec4 accent_hovered{0.388f, 0.620f, 1.0f, 1.0f};
constexpr ImVec4 accent_active{0.239f, 0.475f, 0.878f, 1.0f};
constexpr ImVec4 accent_soft{0.302f, 0.553f, 0.965f, 0.24f};

// Boolean operations always use these colours: add green, subtract red, intersect blue.
constexpr ImVec4 op_add{0.329f, 0.769f, 0.443f, 1.0f};
constexpr ImVec4 op_subtract{0.937f, 0.384f, 0.384f, 1.0f};
constexpr ImVec4 op_intersect{0.380f, 0.612f, 0.980f, 1.0f};

constexpr ImVec4 warning{0.961f, 0.698f, 0.243f, 1.0f};
constexpr ImVec4 danger{0.937f, 0.396f, 0.396f, 1.0f};
constexpr ImVec4 success{0.341f, 0.722f, 0.447f, 1.0f};

// Base sizes in pixels at 100 % display scale.
constexpr float font_size = 15.0f;
constexpr float icon_size = 13.5f;
constexpr float title_font_size = 19.0f;

/// \brief sets the style for a display scale (1.0 = 96 dpi) and loads the fonts.
void apply(float scale);

/// \brief returns the display scale apply() was called with.
float scale();

/// \brief returns a size in pixels at the current display scale.
inline float px(float size)
{
   return size * scale();
}

/// \brief returns the semibold text font.
ImFont* boldFont();

/// \brief returns the larger semibold font for headings.
ImFont* titleFont();

/// \brief packs a colour with an extra alpha factor.
ImU32 color(const ImVec4& c, float alpha = 1.0f);
}  // namespace theme

#endif  // THEME_H
