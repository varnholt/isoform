#include "editor/appearance.h"

#include <algorithm>
#include <cmath>

namespace
{
template <typename Value, std::size_t count>
std::optional<Value> fromName(std::string_view name, const std::array<Value, count>& values, std::string_view (*nameOf)(Value))
{
   const auto found = std::ranges::find_if(values, [&](Value value) { return nameOf(value) == name; });
   if (found == values.end())
   {
      return std::nullopt;
   }
   return *found;
}
}  // namespace

std::string_view themeModeName(ThemeMode mode)
{
   switch (mode)
   {
      case ThemeMode::Dark:
         return "Dark";
      case ThemeMode::Light:
         return "Light";
      case ThemeMode::FollowSystem:
         return "Follow system";
   }
   return "Dark";
}

std::optional<ThemeMode> themeModeFromName(std::string_view name)
{
   return fromName(name, theme_modes, themeModeName);
}

std::string_view accentColorName(AccentColor accent)
{
   switch (accent)
   {
      case AccentColor::Blue:
         return "Blue";
      case AccentColor::Teal:
         return "Teal";
      case AccentColor::Green:
         return "Green";
      case AccentColor::Orange:
         return "Orange";
      case AccentColor::Pink:
         return "Pink";
      case AccentColor::Purple:
         return "Purple";
   }
   return "Blue";
}

std::optional<AccentColor> accentColorFromName(std::string_view name)
{
   return fromName(name, accent_colors, accentColorName);
}

std::string_view iconStyleName(IconStyle style)
{
   switch (style)
   {
      case IconStyle::Porcelain:
         return "Porcelain";
      case IconStyle::Melt:
         return "Melt";
      case IconStyle::Clay:
         return "Clay";
      case IconStyle::Pearl:
         return "Pearl";
      case IconStyle::Plain:
         return "Plain";
   }
   return "Porcelain";
}

std::optional<IconStyle> iconStyleFromName(std::string_view name)
{
   return fromName(name, icon_styles, iconStyleName);
}

float nearestInterfaceScale(float scale)
{
   return *std::ranges::min_element(interface_scales, {}, [scale](float offered) { return std::abs(offered - scale); });
}
