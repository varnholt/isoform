#include "editor/editoricons.h"

#include <map>

const char* editoricons::primitive(const std::string& type_id)
{
   static const std::map<std::string, const char*> icons{
      {"box", ICON_FA_CUBE},
      {"cone", ICON_FA_CARET_UP},
      {"sphere", ICON_FA_CIRCLE},
      {"cylinder", ICON_FA_DATABASE},
      {"tube", ICON_FA_RING},
      {"torus", ICON_FA_LIFE_RING},
      {"pyramid", ICON_FA_MOUND},
      {"octahedron", ICON_FA_DIAMOND},
      {"chamfer_box", ICON_FA_BOX},
      {"chamfer_cyl", ICON_FA_DRUM},
      {"oil_tank", ICON_FA_CAPSULES},
      {"capsule", ICON_FA_PILLS},
      {"spindle", ICON_FA_GEM},
      {"l_ext", ICON_FA_RULER_COMBINED},
      {"gengon", ICON_FA_HEXAGON_NODES},
      {"c_ext", ICON_FA_MAGNET},
      {"ellipsoid", ICON_FA_EGG},
      {"half_space", ICON_FA_SCISSORS},
      {"link", ICON_FA_LINK},
      {"arc", ICON_FA_CIRCLE_NOTCH},
      {"outline", ICON_FA_DRAW_POLYGON},
      {"text", ICON_FA_FONT},
      {"skeleton", ICON_FA_CIRCLE_NODES},
      {"bolt", ICON_FA_SCREWDRIVER},
      {"hex_nut", ICON_FA_CIRCLE_DOT},
      {"spring", ICON_FA_TORNADO},
      {"spur_gear", ICON_FA_GEAR},
      {"enclosure", ICON_FA_BOX_OPEN},
      {"steam_deck", ICON_FA_GAMEPAD},  // the assembly (core/assemblies.h)
   };
   const auto it = icons.find(type_id);
   if (it != icons.end())
   {
      return it->second;
   }
   // the parts of the Steam Deck, as the outliner lists them
   return type_id.starts_with("steam_deck_") ? ICON_FA_GAMEPAD : ICON_FA_SHAPES;
}

const char* editoricons::category(const std::string& category)
{
   static const std::map<std::string, const char*> icons{
      {"Standard Primitives", ICON_FA_CUBE},
      {"Extended Primitives", ICON_FA_CUBES},
      {"More Shapes", ICON_FA_SHAPES},
      {"Mechanical", ICON_FA_GEARS},
      {"Organic", ICON_FA_SEEDLING},
      {"Nature", ICON_FA_MOUNTAIN_SUN},
      {"Cutters", ICON_FA_SCISSORS},
      {"Print helpers", ICON_FA_PRINT},
      {"Lighting", ICON_FA_LIGHTBULB},
      {"Showcase", ICON_FA_GAMEPAD},
   };
   const auto it = icons.find(category);
   return (it != icons.end()) ? it->second : ICON_FA_SHAPES;
}

std::string editoricons::categoryTitle(const std::string& category)
{
   static const std::map<std::string, std::string> titles{
      {"Standard Primitives", "Standard primitives"},
      {"Extended Primitives", "Extended primitives"},
      {"More Shapes", "More shapes"},
   };
   const auto it = titles.find(category);
   return (it != titles.end()) ? it->second : category;
}

std::string editoricons::label(const char* icon, std::string_view name)
{
   return std::string(icon) + "  " + std::string(name);
}
