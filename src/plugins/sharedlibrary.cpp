#include "plugins/sharedlibrary.h"

#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

SharedLibrary::~SharedLibrary()
{
   close();
}

SharedLibrary::SharedLibrary(SharedLibrary&& other) noexcept : _handle(std::exchange(other._handle, nullptr))
{
}

SharedLibrary& SharedLibrary::operator=(SharedLibrary&& other) noexcept
{
   if (this != &other)
   {
      close();
      _handle = std::exchange(other._handle, nullptr);
   }
   return *this;
}

bool SharedLibrary::open(const std::filesystem::path& path, std::string& error)
{
   close();
#ifdef _WIN32
   _handle = LoadLibraryW(path.wstring().c_str());
   if (_handle == nullptr)
   {
      error = "Windows could not load it (error " + std::to_string(GetLastError()) + ")";
   }
#else
   _handle = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
   if (_handle == nullptr)
   {
      const char* reason = dlerror();
      error = (reason != nullptr) ? reason : "the system could not load it";
   }
#endif
   return _handle != nullptr;
}

void* SharedLibrary::symbol(const char* name) const
{
   if (_handle == nullptr)
   {
      return nullptr;
   }
#ifdef _WIN32
   return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(_handle), name));
#else
   return dlsym(_handle, name);
#endif
}

bool SharedLibrary::hasLibraryExtension(const std::filesystem::path& path)
{
#if defined(_WIN32)
   return path.extension() == ".dll";
#elif defined(__APPLE__)
   return path.extension() == ".dylib";
#else
   return path.extension() == ".so";
#endif
}

void SharedLibrary::close()
{
   if (_handle == nullptr)
   {
      return;
   }
#ifdef _WIN32
   FreeLibrary(static_cast<HMODULE>(_handle));
#else
   dlclose(_handle);
#endif
   _handle = nullptr;
}
