#include "core/filepaths.h"

#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

std::string pathToUtf8(const std::filesystem::path& path)
{
   const std::u8string text = path.u8string();
   return {text.begin(), text.end()};
}

std::filesystem::path pathFromUtf8(std::string_view text)
{
   return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::filesystem::path programFolder()
{
#ifdef _WIN32
   wchar_t buffer[MAX_PATH] = {};
   const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
   if ((length > 0) && (length < MAX_PATH))
   {
      return std::filesystem::path(buffer).parent_path();
   }
#else
   std::error_code error;
   const auto program = std::filesystem::read_symlink("/proc/self/exe", error);
   if (!error)
   {
      return program.parent_path();
   }
#endif
   return std::filesystem::current_path();
}

std::filesystem::path settingsFolder()
{
#ifdef __APPLE__
   if (const char* home = std::getenv("HOME"); (home != nullptr) && (*home != '\0'))
   {
      const auto folder = std::filesystem::path(home) / "Library" / "Application Support" / "Isoform";
      std::error_code error;
      std::filesystem::create_directories(folder, error);
      if (!error)
      {
         return folder;
      }
   }
#endif
   return programFolder();
}
