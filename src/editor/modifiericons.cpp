#include "editor/modifiericons.h"

#include <IconsFontAwesome6.h>

#include "core/nodetype.h"
#include "editor/iconset.h"
#include "editor/theme.h"

namespace
{
constexpr const char* generic_icon = ICON_FA_WAND_MAGIC_SPARKLES;
constexpr float icon_cell_width = 1.5f;  // in font sizes, wide enough for the widest glyph

float iconCellWidth()
{
   return ImGui::GetFontSize() * icon_cell_width;
}

void drawIconAt(const ImVec2& min, float height, const char* glyph, ImU32 color)
{
   const ImVec2 size = ImGui::CalcTextSize(glyph);
   const ImVec2 at{min.x + (iconCellWidth() - size.x) * 0.5f, min.y + (height - size.y) * 0.5f};
   ImGui::GetWindowDrawList()->AddText(at, color, glyph);
}
}  // namespace

const char* modifiericons::glyph(const std::string& icon_name)
{
   const char* icon = iconset::modifier(icon_name);
   return (icon != nullptr) ? icon : generic_icon;
}

const char* modifiericons::glyphOf(const NodeType* type)
{
   return (type != nullptr) ? glyph(type->icon) : generic_icon;
}

void modifiericons::drawIcon(const char* glyph, const ImVec4& color)
{
   const float height = ImGui::GetFrameHeight();
   drawIconAt(ImGui::GetCursorScreenPos(), height, glyph, theme::color(color));
   ImGui::Dummy({iconCellWidth(), height});
}

bool modifiericons::selectable(const NodeType& type)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float height = ImGui::GetTextLineHeight();
   // the label is drawn after the icon; the id keeps entries with the same name apart
   const bool clicked = ImGui::Selectable(("##" + type.id).c_str());
   // colours through GetColorU32, so a surrounding BeginDisabled greys them too
   drawIconAt(min, height, glyphOf(&type), ImGui::GetColorU32(ImGuiCol_TextDisabled));
   const float text_x = min.x + iconCellWidth() + ImGui::GetStyle().ItemInnerSpacing.x;
   ImGui::GetWindowDrawList()->AddText({text_x, min.y}, ImGui::GetColorU32(ImGuiCol_Text), type.name.c_str());
   return clicked;
}
