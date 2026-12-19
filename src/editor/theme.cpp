#include "editor/theme.h"

#include <IconsFontAwesome6.h>

#include <cstddef>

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
float display_scale = 1.0f;
ImFont* bold_font = nullptr;
ImFont* title_font = nullptr;

// Font Awesome glyphs sit a little low next to Inter's capitals; this lifts them onto the text line.
constexpr float icon_baseline_shift = 0.5f;
// Icons get a fixed advance so icon buttons and outliner columns line up.
constexpr float icon_advance_factor = 1.25f;
constexpr float fallback_font_size = 13.0f;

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

   static const ImWchar icon_ranges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};
   const float icon_pixels = pixels * (icon_size / font_size);
   ImFontConfig icons;
   icons.MergeMode = true;
   icons.FontDataOwnedByAtlas = false;
   icons.PixelSnapH = true;
   icons.GlyphMinAdvanceX = icon_pixels * icon_advance_factor;
   icons.GlyphOffset.y = -icon_baseline_shift * display_scale;
   io.Fonts->AddFontFromMemoryTTF(
      const_cast<unsigned char*>(iconSolidFont), static_cast<int>(iconSolidFont_size), icon_pixels, &icons, icon_ranges
   );
   return font;
}

void loadFonts()
{
   ImGuiIO& io = ImGui::GetIO();
   io.Fonts->Clear();
   ImFont* regular = addTextFont(interRegularFont, interRegularFont_size, font_size * display_scale);
   bold_font = addTextFont(interSemiBoldFont, interSemiBoldFont_size, font_size * display_scale);
   title_font = addTextFont(interSemiBoldFont, interSemiBoldFont_size, title_font_size * display_scale);
   if ((regular == nullptr) || (bold_font == nullptr) || (title_font == nullptr))
   {
      // ImGui's own font is better than starting without text.
      io.Fonts->Clear();
      ImFontConfig fallback;
      fallback.SizePixels = fallback_font_size * display_scale;
      regular = io.Fonts->AddFontDefault(&fallback);
      bold_font = regular;
      title_font = regular;
   }
   io.FontDefault = regular;
}

void setColors(ImGuiStyle& style)
{
   ImVec4* c = style.Colors;
   const ImVec4 transparent{0, 0, 0, 0};

   c[ImGuiCol_Text] = text;
   c[ImGuiCol_TextDisabled] = text_dim;
   c[ImGuiCol_WindowBg] = panel_background;
   c[ImGuiCol_ChildBg] = transparent;
   c[ImGuiCol_PopupBg] = raised_background;
   c[ImGuiCol_Border] = border;
   c[ImGuiCol_BorderShadow] = transparent;
   c[ImGuiCol_FrameBg] = field_background;
   c[ImGuiCol_FrameBgHovered] = field_hovered;
   c[ImGuiCol_FrameBgActive] = field_active;
   c[ImGuiCol_TitleBg] = app_background;
   c[ImGuiCol_TitleBgActive] = app_background;
   c[ImGuiCol_TitleBgCollapsed] = app_background;
   c[ImGuiCol_MenuBarBg] = app_background;
   c[ImGuiCol_ScrollbarBg] = transparent;
   c[ImGuiCol_ScrollbarGrab] = {1, 1, 1, 0.12f};
   c[ImGuiCol_ScrollbarGrabHovered] = {1, 1, 1, 0.20f};
   c[ImGuiCol_ScrollbarGrabActive] = {1, 1, 1, 0.28f};
   c[ImGuiCol_CheckMark] = {1, 1, 1, 1};
   c[ImGuiCol_SliderGrab] = accent;
   c[ImGuiCol_SliderGrabActive] = accent_hovered;
   c[ImGuiCol_Button] = field_background;
   c[ImGuiCol_ButtonHovered] = field_hovered;
   c[ImGuiCol_ButtonActive] = field_active;
   c[ImGuiCol_Header] = accent_soft;
   c[ImGuiCol_HeaderHovered] = {1, 1, 1, 0.06f};
   c[ImGuiCol_HeaderActive] = {1, 1, 1, 0.10f};
   c[ImGuiCol_Separator] = border;
   c[ImGuiCol_SeparatorHovered] = accent;
   c[ImGuiCol_SeparatorActive] = accent_hovered;
   c[ImGuiCol_ResizeGrip] = transparent;
   c[ImGuiCol_ResizeGripHovered] = accent_soft;
   c[ImGuiCol_ResizeGripActive] = accent;
   c[ImGuiCol_Tab] = app_background;
   c[ImGuiCol_TabHovered] = raised_background;
   c[ImGuiCol_TabSelected] = panel_background;
   c[ImGuiCol_TabSelectedOverline] = accent;
   c[ImGuiCol_TabDimmed] = app_background;
   c[ImGuiCol_TabDimmedSelected] = panel_background;
   c[ImGuiCol_TabDimmedSelectedOverline] = transparent;
   c[ImGuiCol_DockingPreview] = accent_soft;
   c[ImGuiCol_DockingEmptyBg] = app_background;
   c[ImGuiCol_PlotHistogram] = accent;
   c[ImGuiCol_PlotHistogramHovered] = accent_hovered;
   c[ImGuiCol_TableHeaderBg] = raised_background;
   c[ImGuiCol_TableBorderStrong] = border;
   c[ImGuiCol_TableBorderLight] = border;
   c[ImGuiCol_TableRowBg] = transparent;
   c[ImGuiCol_TableRowBgAlt] = {1, 1, 1, 0.02f};
   c[ImGuiCol_TextLink] = accent_hovered;
   c[ImGuiCol_TextSelectedBg] = {accent.x, accent.y, accent.z, 0.35f};
   c[ImGuiCol_DragDropTarget] = accent;
   c[ImGuiCol_NavCursor] = accent;
   c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.55f};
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

void apply(float scale)
{
   display_scale = scale;
   ImGuiStyle& style = ImGui::GetStyle();
   setSizes(style);
   setColors(style);
   style.ScaleAllSizes(scale);
   loadFonts();
}

float scale()
{
   return display_scale;
}

ImFont* boldFont()
{
   return bold_font;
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
