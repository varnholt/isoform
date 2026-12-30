#include "editor/modifiericons.h"

#include <IconsFontAwesome6.h>

#include <map>

#include "core/nodetype.h"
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
   // The names a node file may give with @icon; the README lists them.
   static const std::map<std::string, const char*> icons{
      {"bend", ICON_FA_ARROW_TURN_UP},
      {"twist", ICON_FA_TORNADO},
      {"taper", ICON_FA_FILTER},
      {"stretch", ICON_FA_ARROWS_LEFT_RIGHT_TO_LINE},
      {"mirror", ICON_FA_RIGHT_LEFT},
      {"grid_array", ICON_FA_GRIP},
      {"circular_array", ICON_FA_SPINNER},
      {"radial", ICON_FA_FAN},
      {"extrude", ICON_FA_ARROW_UP_FROM_BRACKET},
      {"revolve", ICON_FA_ARROWS_SPIN},
      {"helix", ICON_FA_DNA},
      {"spiral", ICON_FA_HURRICANE},
      {"inflate", ICON_FA_CLOUD},
      {"ripple", ICON_FA_WATER},
      {"noise", ICON_FA_BRAILLE},
      {"broken_faces", ICON_FA_GEM},
      {"rock_layers", ICON_FA_LAYER_GROUP},
      {"rock_cracks", ICON_FA_BOLT},
      {"weathered_pits", ICON_FA_COOKIE},
      {"limit_area", ICON_FA_CROP},
      {"shell", ICON_FA_BULLSEYE},
      {"slice", ICON_FA_SCISSORS},
      {"offset", ICON_FA_EXPAND},
      {"outline", ICON_FA_VECTOR_SQUARE},
      {"move", ICON_FA_UP_DOWN_LEFT_RIGHT},
      {"surface_map", ICON_FA_CHESS_BOARD},
   };
   const auto it = icons.find(icon_name);
   return (it != icons.end()) ? it->second : generic_icon;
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
