#ifndef SHAREDLIBRARY_H
#define SHAREDLIBRARY_H

#include <filesystem>
#include <string>

/// \brief a loaded .dll, .so or .dylib. The library stays loaded until the object goes away.
class SharedLibrary
{
public:
   SharedLibrary() = default;
   ~SharedLibrary();
   SharedLibrary(const SharedLibrary&) = delete;
   SharedLibrary& operator=(const SharedLibrary&) = delete;
   SharedLibrary(SharedLibrary&& other) noexcept;
   SharedLibrary& operator=(SharedLibrary&& other) noexcept;

   /// \brief loads the library; false with a reason in error when the system refuses it.
   bool open(const std::filesystem::path& path, std::string& error);

   /// \brief returns the exported function or variable with this name, or nullptr.
   void* symbol(const char* name) const;

   /// \brief true for the file extension shared libraries have on this system.
   static bool hasLibraryExtension(const std::filesystem::path& path);

private:
   void close();
   void* _handle = nullptr;
};

#endif  // SHAREDLIBRARY_H
