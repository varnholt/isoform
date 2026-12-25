#include "editor/systemtheme.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#include <cstdio>
#include <cstdlib>
#include <string>
#endif

#ifdef __EMSCRIPTEN__
// clang-format off
EM_JS(int, browserPrefersLight, (), {
   return (window.matchMedia && window.matchMedia('(prefers-color-scheme: light)').matches) ? 1 : 0;
});
// clang-format on
#endif

namespace
{
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
// the first line a command prints, empty when it fails
std::string firstOutputLine(const char* command)
{
   std::string line;
   FILE* pipe = popen(command, "r");
   if (pipe == nullptr)
   {
      return line;
   }
   char buffer[128];
   if (std::fgets(buffer, sizeof(buffer), pipe) != nullptr)
   {
      line = buffer;
   }
   pclose(pipe);
   return line;
}
#endif
}  // namespace

bool systemPrefersLight()
{
#if defined(_WIN32)
   DWORD light = 0;
   DWORD size = sizeof(light);
   const LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme",
      RRF_RT_REG_DWORD,
      nullptr,
      &light,
      &size
   );
   return (status == ERROR_SUCCESS) && (light != 0);
#elif defined(__EMSCRIPTEN__)
   return browserPrefersLight() != 0;
#elif defined(__APPLE__)
   // prints "Dark" in dark mode and fails in light mode
   return firstOutputLine("defaults read -g AppleInterfaceStyle 2>/dev/null").find("Dark") == std::string::npos;
#else
   const std::string scheme = firstOutputLine("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null");
   if (scheme.find("prefer-light") != std::string::npos)
   {
      return true;
   }
   if (scheme.find("prefer-dark") != std::string::npos)
   {
      return false;
   }
   // "default", or no GNOME settings: a theme named like Adwaita:dark or Breeze-Dark says dark
   const char* gtk_theme = std::getenv("GTK_THEME");
   if (gtk_theme == nullptr)
   {
      return !scheme.empty();
   }
   const std::string name = gtk_theme;
   return (name.find("dark") == std::string::npos) && (name.find("Dark") == std::string::npos);
#endif
}
