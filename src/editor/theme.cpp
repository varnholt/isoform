#include "editor/theme.h"

#include <IconsFontAwesome6.h>

#include <array>
#include <chrono>
#include <cstddef>

#include "editor/iconset.h"
#include "editor/systemtheme.h"

extern const unsigned char codeFontFile[];
extern const std::size_t codeFontFile_size;
extern const unsigned char interRegularFont[];
extern const std::size_t interRegularFont_size;
extern const unsigned char interSemiBoldFont[];
extern const std::size_t interSemiBoldFont_size;
extern const unsigned char iconSolidFont[];
extern const std::size_t iconSolidFont_size;

namespace theme
{
namespace
{
float draw_scale = 1.0f;
bool fonts_loaded = false;
ImFont* bold_font = nullptr;
ImFont* title_font = nullptr;
ImFont* large_icon_font = nullptr;
ImFont* code_font = nullptr;

// how often a theme that follows the system asks for the system's preference again
constexpr auto system_check_interval = std::chrono::seconds(2);

struct ThemeInUse
{
   bool light = false;
   AccentColor accent = AccentColor::Blue;
   IconStyle icons = IconStyle::Porcelain;
   ThemeMode mode = ThemeMode::Dark;
   bool system_light = false;
   std::chrono::steady_clock::time_point system_checked;
};
ThemeInUse in_use;

// hover and press shades of the accent: lighter on the dark theme, darker on the light one
constexpr float accent_hover_lighten = 0.15f;
constexpr float accent_press_darken = 0.88f;
constexpr float accent_hover_darken_light = 0.88f;
constexpr float accent_press_darken_light = 0.76f;
constexpr float accent_soft_alpha = 0.24f;

ImVec4 scaled(const ImVec4& c, float factor)
{
   return {c.x * factor, c.y * factor, c.z * factor, c.w};
}

ImVec4 towardWhite(const ImVec4& c, float amount)
{
   return {c.x + (1.0f - c.x) * amount, c.y + (1.0f - c.y) * amount, c.z + (1.0f - c.z) * amount, c.w};
}

Colors darkColors()
{
   Colors c;
   c.app_background = {0.082f, 0.086f, 0.098f, 1.0f};
   c.panel_background = {0.118f, 0.122f, 0.137f, 1.0f};
   c.raised_background = {0.145f, 0.149f, 0.169f, 1.0f};
   c.field_background = {0.192f, 0.196f, 0.224f, 1.0f};
   c.field_hovered = {0.227f, 0.231f, 0.263f, 1.0f};
   c.field_active = {0.259f, 0.263f, 0.302f, 1.0f};
   c.border = {0.216f, 0.220f, 0.247f, 1.0f};
   c.text = {0.910f, 0.914f, 0.929f, 1.0f};
   c.text_dim = {0.580f, 0.592f, 0.635f, 1.0f};
   c.text_faint = {0.420f, 0.427f, 0.467f, 1.0f};
   c.text_on_fill = {1.0f, 1.0f, 1.0f, 1.0f};
   c.op_add = {0.329f, 0.769f, 0.443f, 1.0f};
   c.op_subtract = {0.937f, 0.384f, 0.384f, 1.0f};
   c.op_intersect = {0.380f, 0.612f, 0.980f, 1.0f};
   c.warning = {0.961f, 0.698f, 0.243f, 1.0f};
   c.danger = {0.937f, 0.396f, 0.396f, 1.0f};
   c.success = {0.341f, 0.722f, 0.447f, 1.0f};
   c.badge_symbol = {0.063f, 0.071f, 0.086f, 1.0f};
   c.tint = {1.0f, 1.0f, 1.0f, 1.0f};
   c.check_mark = {1.0f, 1.0f, 1.0f, 1.0f};
   c.overlay_button = {0.0f, 0.0f, 0.0f, 0.35f};
   c.modal_dim = {0.0f, 0.0f, 0.0f, 0.55f};
   return c;  // the viewport keeps the look of rendered pictures (ViewportColors' defaults)
}

Colors lightColors()
{
   Colors c;
   c.app_background = {0.831f, 0.839f, 0.859f, 1.0f};
   c.panel_background = {0.957f, 0.961f, 0.969f, 1.0f};
   c.raised_background = {1.0f, 1.0f, 1.0f, 1.0f};
   c.field_background = {0.886f, 0.894f, 0.914f, 1.0f};
   c.field_hovered = {0.839f, 0.851f, 0.875f, 1.0f};
   c.field_active = {0.788f, 0.804f, 0.835f, 1.0f};
   c.border = {0.792f, 0.804f, 0.831f, 1.0f};
   c.text = {0.106f, 0.114f, 0.133f, 1.0f};
   c.text_dim = {0.341f, 0.361f, 0.408f, 1.0f};
   c.text_faint = {0.522f, 0.541f, 0.588f, 1.0f};
   c.text_on_fill = {1.0f, 1.0f, 1.0f, 1.0f};
   c.op_add = {0.176f, 0.596f, 0.290f, 1.0f};
   c.op_subtract = {0.839f, 0.247f, 0.247f, 1.0f};
   c.op_intersect = {0.200f, 0.443f, 0.878f, 1.0f};
   c.warning = {0.761f, 0.475f, 0.024f, 1.0f};
   c.danger = {0.808f, 0.200f, 0.200f, 1.0f};
   c.success = {0.157f, 0.557f, 0.282f, 1.0f};
   c.badge_symbol = {1.0f, 1.0f, 1.0f, 1.0f};
   c.tint = {0.0f, 0.0f, 0.0f, 1.0f};
   c.check_mark = c.text;
   c.overlay_button = {1.0f, 1.0f, 1.0f, 0.6f};
   c.modal_dim = {0.0f, 0.0f, 0.0f, 0.25f};
   c.viewport.backdrop_below = {0.36f, 0.37f, 0.40f};
   c.viewport.backdrop_above = {0.78f, 0.80f, 0.84f};
   c.viewport.grid_minor = {0.10f, 0.11f, 0.13f};
   c.viewport.grid_major = {0.05f, 0.05f, 0.06f};
   return c;
}

Colors makeColors(bool light, AccentColor accent_choice)
{
   Colors c = light ? lightColors() : darkColors();
   const ImVec4 accent = accentColor(accent_choice);
   c.accent = accent;
   c.accent_hovered = light ? scaled(accent, accent_hover_darken_light) : towardWhite(accent, accent_hover_lighten);
   c.accent_active = scaled(accent, light ? accent_press_darken_light : accent_press_darken);
   c.accent_soft = {accent.x, accent.y, accent.z, accent_soft_alpha};
   return c;
}

Colors current_colors = makeColors(false, AccentColor::Blue);

bool wantsLight(ThemeMode mode)
{
   switch (mode)
   {
      case ThemeMode::Dark:
         return false;
      case ThemeMode::Light:
         return true;
      case ThemeMode::FollowSystem:
         break;
   }
   const auto now = std::chrono::steady_clock::now();
   if ((in_use.mode != ThemeMode::FollowSystem) || ((now - in_use.system_checked) >= system_check_interval))
   {
      in_use.system_light = systemPrefersLight();
      in_use.system_checked = now;
   }
   return in_use.system_light;
}

// Font Awesome glyphs sit a little low next to Inter's capitals; this lifts them onto the text line.
constexpr float icon_baseline_shift = 0.5f;
// Icons get a fixed advance so icon buttons and outliner columns line up.
constexpr float icon_advance_factor = 1.25f;
constexpr float code_font_size = 14.0f;
constexpr float off_icon_alpha = 0.35f;
constexpr float fallback_font_size = 13.0f;

constexpr ImWchar icon_ranges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};

ImFont* addTextFont(const unsigned char* data, std::size_t size, float pixels)
{
   ImGuiIO& io = ImGui::GetIO();
   ImFontConfig letters;
   letters.FontDataOwnedByAtlas = false;
   letters.OversampleH = 2;
   ImFont* font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), pixels, &letters);
   if (font == nullptr)
   {
      return nullptr;
   }

   const float icon_pixels = pixels * (icon_size / font_size);
   ImFontConfig icons;
   icons.MergeMode = true;
   icons.FontDataOwnedByAtlas = false;
   icons.PixelSnapH = true;
   icons.GlyphMinAdvanceX = icon_pixels * icon_advance_factor;
   icons.GlyphOffset.y = -icon_baseline_shift * draw_scale;
   io.Fonts->AddFontFromMemoryTTF(
      const_cast<unsigned char*>(iconSolidFont), static_cast<int>(iconSolidFont_size), icon_pixels, &icons, icon_ranges
   );
   return font;
}

ImFont* addLargeIconFont()
{
   ImFontConfig icons;
   icons.FontDataOwnedByAtlas = false;
   icons.PixelSnapH = true;
   return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
      const_cast<unsigned char*>(iconSolidFont), static_cast<int>(iconSolidFont_size), large_icon_size * draw_scale, &icons, icon_ranges
   );
}

void loadFonts()
{
   ImGuiIO& io = ImGui::GetIO();
   io.Fonts->Clear();
   ImFont* regular = addTextFont(interRegularFont, interRegularFont_size, font_size * draw_scale);
   bold_font = addTextFont(interSemiBoldFont, interSemiBoldFont_size, font_size * draw_scale);
   title_font = addTextFont(interSemiBoldFont, interSemiBoldFont_size, title_font_size * draw_scale);
   code_font = addTextFont(codeFontFile, codeFontFile_size, code_font_size * draw_scale);
   large_icon_font = addLargeIconFont();
   if ((regular == nullptr) || (large_icon_font == nullptr) || (bold_font == nullptr) || (title_font == nullptr) || (code_font == nullptr))
   {
      // ImGui's own font is better than starting without text.
      io.Fonts->Clear();
      ImFontConfig fallback;
      fallback.SizePixels = fallback_font_size * draw_scale;
      regular = io.Fonts->AddFontDefault(&fallback);
      bold_font = regular;
      title_font = regular;
      code_font = regular;
      large_icon_font = regular;
      io.FontDefault = regular;
      return;
   }
   io.FontDefault = regular;
   const std::array<iconset::Target, 5> targets{{
      {regular, picture_icon_size * draw_scale},
      {bold_font, picture_icon_size * draw_scale},
      {title_font, title_picture_icon_size * draw_scale},
      {code_font, picture_icon_size * draw_scale},
      {large_icon_font, large_picture_icon_size * draw_scale},
   }};
   iconset::build(*io.Fonts, in_use.icons, targets, draw_scale);
}

void setColors(ImGuiStyle& style)
{
   const Colors& t = current_colors;
   const auto tint = [&t](float alpha) { return ImVec4{t.tint.x, t.tint.y, t.tint.z, alpha}; };
   ImVec4* c = style.Colors;
   const ImVec4 transparent{0, 0, 0, 0};

   c[ImGuiCol_Text] = t.text;
   c[ImGuiCol_TextDisabled] = t.text_dim;
   c[ImGuiCol_WindowBg] = t.panel_background;
   c[ImGuiCol_ChildBg] = transparent;
   c[ImGuiCol_PopupBg] = t.raised_background;
   c[ImGuiCol_Border] = t.border;
   c[ImGuiCol_BorderShadow] = transparent;
   c[ImGuiCol_FrameBg] = t.field_background;
   c[ImGuiCol_FrameBgHovered] = t.field_hovered;
   c[ImGuiCol_FrameBgActive] = t.field_active;
   c[ImGuiCol_TitleBg] = t.app_background;
   c[ImGuiCol_TitleBgActive] = t.app_background;
   c[ImGuiCol_TitleBgCollapsed] = t.app_background;
   c[ImGuiCol_MenuBarBg] = t.app_background;
   c[ImGuiCol_ScrollbarBg] = transparent;
   c[ImGuiCol_ScrollbarGrab] = tint(0.12f);
   c[ImGuiCol_ScrollbarGrabHovered] = tint(0.20f);
   c[ImGuiCol_ScrollbarGrabActive] = tint(0.28f);
   c[ImGuiCol_CheckMark] = t.check_mark;
   c[ImGuiCol_SliderGrab] = t.accent;
   c[ImGuiCol_SliderGrabActive] = t.accent_hovered;
   c[ImGuiCol_Button] = t.field_background;
   c[ImGuiCol_ButtonHovered] = t.field_hovered;
   c[ImGuiCol_ButtonActive] = t.field_active;
   c[ImGuiCol_Header] = t.accent_soft;
   c[ImGuiCol_HeaderHovered] = tint(0.06f);
   c[ImGuiCol_HeaderActive] = tint(0.10f);
   c[ImGuiCol_Separator] = t.border;
   c[ImGuiCol_SeparatorHovered] = t.accent;
   c[ImGuiCol_SeparatorActive] = t.accent_hovered;
   c[ImGuiCol_ResizeGrip] = transparent;
   c[ImGuiCol_ResizeGripHovered] = t.accent_soft;
   c[ImGuiCol_ResizeGripActive] = t.accent;
   c[ImGuiCol_Tab] = t.app_background;
   c[ImGuiCol_TabHovered] = t.raised_background;
   c[ImGuiCol_TabSelected] = t.panel_background;
   c[ImGuiCol_TabSelectedOverline] = t.accent;
   c[ImGuiCol_TabDimmed] = t.app_background;
   c[ImGuiCol_TabDimmedSelected] = t.panel_background;
   c[ImGuiCol_TabDimmedSelectedOverline] = transparent;
   c[ImGuiCol_DockingPreview] = t.accent_soft;
   c[ImGuiCol_DockingEmptyBg] = t.app_background;
   c[ImGuiCol_PlotHistogram] = t.accent;
   c[ImGuiCol_PlotHistogramHovered] = t.accent_hovered;
   c[ImGuiCol_TableHeaderBg] = t.raised_background;
   c[ImGuiCol_TableBorderStrong] = t.border;
   c[ImGuiCol_TableBorderLight] = t.border;
   c[ImGuiCol_TableRowBg] = transparent;
   c[ImGuiCol_TableRowBgAlt] = tint(0.02f);
   c[ImGuiCol_TextLink] = t.accent_hovered;
   c[ImGuiCol_TextSelectedBg] = {t.accent.x, t.accent.y, t.accent.z, 0.35f};
   c[ImGuiCol_DragDropTarget] = t.accent;
   c[ImGuiCol_NavCursor] = t.accent;
   c[ImGuiCol_ModalWindowDimBg] = t.modal_dim;
}

void setSizes(ImGuiStyle& style)
{
   style = ImGuiStyle();
   style.WindowPadding = {12, 12};
   style.FramePadding = {6, 4};
   style.CellPadding = {6, 4};
   style.ItemSpacing = {8, 6};
   style.ItemInnerSpacing = {6, 4};
   style.IndentSpacing = 16;
   style.ScrollbarSize = 11;
   style.GrabMinSize = 10;
   style.WindowBorderSize = 1;
   style.ChildBorderSize = 1;
   style.PopupBorderSize = 1;
   style.FrameBorderSize = 0;
   style.TabBorderSize = 0;
   style.TabBarBorderSize = 1;
   style.TabBarOverlineSize = 2;
   style.WindowRounding = 6;
   style.ChildRounding = 4;
   style.FrameRounding = 4;
   style.PopupRounding = 6;
   style.ScrollbarRounding = 6;
   style.GrabRounding = 4;
   style.TabRounding = 4;
   style.WindowTitleAlign = {0.0f, 0.5f};
   style.WindowMenuButtonPosition = ImGuiDir_None;
   style.SeparatorTextBorderSize = 1;
   style.SeparatorTextPadding = {0, 4};
   style.DockingSeparatorSize = 3;
   style.SelectableTextAlign = {0, 0.5f};
}
}  // namespace

bool update(const Appearance& appearance, float display_scale)
{
   const bool light = wantsLight(appearance.theme);
   in_use.mode = appearance.theme;
   const float scale = display_scale * nearestInterfaceScale(appearance.interface_scale);
   const bool rescale = !fonts_loaded || (scale != draw_scale) || (appearance.icons != in_use.icons);
   if (!rescale && (light == in_use.light) && (appearance.accent == in_use.accent))
   {
      return false;
   }
   in_use.light = light;
   in_use.accent = appearance.accent;
   in_use.icons = appearance.icons;
   current_colors = makeColors(light, appearance.accent);
   ImGuiStyle& style = ImGui::GetStyle();
   if (rescale)
   {
      draw_scale = scale;
      setSizes(style);
      style.ScaleAllSizes(scale);
      loadFonts();
      fonts_loaded = true;
   }
   setColors(style);
   return rescale;
}

float scale()
{
   return draw_scale;
}

const Colors& colors()
{
   return current_colors;
}

bool isLight()
{
   return in_use.light;
}

IconStyle iconStyle()
{
   return in_use.icons;
}

ImVec4 accentColor(AccentColor accent)
{
   switch (accent)
   {
      case AccentColor::Blue:
         return {0.302f, 0.553f, 0.965f, 1.0f};
      case AccentColor::Teal:
         return {0.141f, 0.643f, 0.651f, 1.0f};
      case AccentColor::Green:
         return {0.298f, 0.686f, 0.314f, 1.0f};
      case AccentColor::Orange:
         return {0.937f, 0.533f, 0.180f, 1.0f};
      case AccentColor::Pink:
         return {0.894f, 0.345f, 0.592f, 1.0f};
      case AccentColor::Purple:
         return {0.584f, 0.427f, 0.910f, 1.0f};
   }
   return {0.302f, 0.553f, 0.965f, 1.0f};
}

ImFont* boldFont()
{
   return bold_font;
}

ImVec4 offIcon(const ImVec4& color)
{
   return (in_use.icons == IconStyle::Plain) ? color : ImVec4{color.x, color.y, color.z, color.w * off_icon_alpha};
}

ImFont* largeIconFont()
{
   return large_icon_font;
}

ImFont* codeFont()
{
   return code_font;
}

ImFont* titleFont()
{
   return title_font;
}

ImU32 color(const ImVec4& c, float alpha)
{
   return ImGui::ColorConvertFloat4ToU32({c.x, c.y, c.z, c.w * alpha});
}
}  // namespace theme
