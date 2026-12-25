#ifndef SHADERTESTHELPERS_H
#define SHADERTESTHELPERS_H

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "core/nodelibrary.h"

/// \brief returns the node library compiled into the program.
inline NodeLibrary embeddedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}

/// \brief writes generated code for tools/check_glsl.py when it asks for it (it sets SHADER_DUMP_DIR), so the code is
/// compiled by a real GLSL compiler.
inline void dumpForValidation(const std::string& file_name, const std::string& text)
{
   const auto* folder = std::getenv("SHADER_DUMP_DIR");
   if (folder == nullptr)
   {
      return;
   }
   std::filesystem::create_directories(folder);
   std::ofstream(std::filesystem::path(folder) / file_name) << text;
}

#endif  // SHADERTESTHELPERS_H
