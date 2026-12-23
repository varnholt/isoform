#include "core/matcaps.h"

#include <algorithm>

#include "core/embeddedfiles.h"

const std::vector<Matcap>& matcaps()
{
   static const std::vector<Matcap> list{
      {"clay_red", "Red clay"},
      {"white_clay", "White clay"},
      {"grey_skin", "Grey skin"},
      {"dark_wax", "Dark wax"},
      {"chrome", "Chrome"},
      {"toon", "Toon"},
   };
   return list;
}

bool isMatcap(std::string_view name)
{
   return std::ranges::find(matcaps(), name, &Matcap::name) != matcaps().end();
}

std::string matcapImage(std::string_view name)
{
   if (!isMatcap(name))
   {
      return {};
   }
   return embeddedText("resources/matcaps/" + std::string(name) + ".png");
}
