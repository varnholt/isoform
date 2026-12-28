#ifndef UVOBJWRITER_H
#define UVOBJWRITER_H

#include <ostream>
#include <string>

#include "asset/uvunwrap.h"

/// \brief writes the mesh as a Wavefront OBJ object with texture coordinates (v, vt, f v/vt);
/// \p material names the material the faces use, empty for none.
/// \p vertices_before counts the vertices already in the file, whose numbering the faces continue. Returns false on a
/// stream error.
bool writeUvObj(std::ostream& out, const UvMesh& mesh, const std::string& name, const std::string& material, size_t vertices_before = 0);

#endif  // UVOBJWRITER_H
