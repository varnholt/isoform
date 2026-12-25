#ifndef APPEARANCE_H
#define APPEARANCE_H

#include <array>
#include <optional>
#include <string_view>

/// \brief which colour theme the editor uses.
enum class ThemeMode
{
   Dark,
   Light,
   FollowSystem  //!< dark or light, as the operating system or the browser prefers
};

/// \brief the colour of selections, active tools and sliders.
enum class AccentColor
{
   Blue,
   Teal,
   Green,
   Orange,
   Pink,
   Purple
};

/// \brief how the editor looks: the user's choice, kept in the settings.
struct Appearance
{
   bool operator==(const Appearance&) const = default;
   ThemeMode theme = ThemeMode::Dark;
   float interface_scale = 1.0f;  //!< text and controls, on top of the display's own scale
   AccentColor accent = AccentColor::Blue;
};

/// the interface sizes the View menu offers
constexpr std::array<float, 7> interface_scales = {0.85f, 1.0f, 1.15f, 1.3f, 1.5f, 1.75f, 2.0f};

constexpr std::array<ThemeMode, 3> theme_modes = {ThemeMode::Dark, ThemeMode::Light, ThemeMode::FollowSystem};

constexpr std::array<AccentColor, 6> accent_colors =
   {AccentColor::Blue, AccentColor::Teal, AccentColor::Green, AccentColor::Orange, AccentColor::Pink, AccentColor::Purple};

/// \brief the name in the settings file and in the menu, e.g. "Follow system".
std::string_view themeModeName(ThemeMode mode);
std::optional<ThemeMode> themeModeFromName(std::string_view name);

/// \brief the name in the settings file and in the menu, e.g. "Teal".
std::string_view accentColorName(AccentColor accent);
std::optional<AccentColor> accentColorFromName(std::string_view name);

/// \brief the offered interface size nearest to a value, so a hand-edited settings file cannot make the editor unusable.
float nearestInterfaceScale(float scale);

#endif  // APPEARANCE_H
