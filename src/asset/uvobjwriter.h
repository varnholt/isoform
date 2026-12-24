#ifndef UVOBJWRITER_H
#define UVOBJWRITER_H

#include <ostream>
#include <string>

#include "asset/uvunwrap.h"

/// \brief writes the mesh as a Wavefront OBJ object with texture coordinates (v, vt, f v/vt);
/// \p material names the material the faces use, empty for none. Returns false on a stream error.
bool writeUvObj(std::ostream& out, const UvMesh& mesh, const std::string& name, const std::string& material);

#endif  // UVOBJWRITER_H
