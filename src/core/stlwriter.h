#ifndef STLWRITER_H
#define STLWRITER_H

#include <filesystem>
#include <string>

#include "core/mesh.h"

/// \brief writes a binary STL file. Coordinates are millimetres, which is what slicers assume.
bool writeStl(const std::filesystem::path& path, const Mesh& mesh, std::string& error);

#endif  // STLWRITER_H
