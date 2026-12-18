#include "core/units.h"

#include <cstdio>

namespace
{
constexpr auto millimetres_per_centimetre = 10.0;
constexpr auto millimetres_per_metre = 1000.0;
constexpr auto millimetres_per_inch = 25.4;
constexpr auto format_buffer_size = 64;
constexpr auto format_decimals = 3;
}  // namespace

const char* unitSuffix(DisplayUnit unit)
{
   switch (unit)
   {
      case DisplayUnit::Millimetre:
         return "mm";
      case DisplayUnit::Centimetre:
         return "cm";
      case DisplayUnit::Metre:
         return "m";
      case DisplayUnit::Inch:
         return "in";
   }
   return "mm";
}

double millimetresPerUnit(DisplayUnit unit)
{
   switch (unit)
   {
      case DisplayUnit::Millimetre:
         return 1.0;
      case DisplayUnit::Centimetre:
         return millimetres_per_centimetre;
      case DisplayUnit::Metre:
         return millimetres_per_metre;
      case DisplayUnit::Inch:
         return millimetres_per_inch;
   }
   return 1.0;
}

double toDisplay(double millimetres, DisplayUnit unit)
{
   return millimetres / millimetresPerUnit(unit);
}

double fromDisplay(double value, DisplayUnit unit)
{
   return value * millimetresPerUnit(unit);
}

std::string formatLength(double millimetres, DisplayUnit unit)
{
   char buffer[format_buffer_size];
   std::snprintf(buffer, sizeof(buffer), "%.*f", format_decimals, toDisplay(millimetres, unit));

   // trailing zeros only add noise: "20.000" reads better as "20" and "12.500" as "12.5"
   std::string text = buffer;
   text.erase(text.find_last_not_of('0') + 1);
   if (text.back() == '.')
   {
      text.pop_back();
   }
   if (text == "-0")
   {
      text = "0";
   }
   return text + " " + unitSuffix(unit);
}
