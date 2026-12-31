#include "editor/editoricons.h"

#include <map>

#include "editor/iconset.h"

const char* editoricons::primitive(const std::string& type_id)
{
   // the parts of the Steam Deck, as the outliner lists them
   const char* icon = iconset::shape(type_id.starts_with("steam_deck_") ? "steam_deck" : type_id);
   return (icon != nullptr) ? icon : ICON_FA_SHAPES;
}

const char* editoricons::category(const std::string& category)
{
   const char* icon = iconset::category(category);
   return (icon != nullptr) ? icon : ICON_FA_SHAPES;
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
