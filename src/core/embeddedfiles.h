#ifndef EMBEDDEDFILES_H
#define EMBEDDEDFILES_H

#include <string>
#include <string_view>
#include <vector>

#include "core/shaderform.h"

/// \brief a text file compiled into the program (library/ and shaders/ of the source tree).
struct EmbeddedFile
{
   std::string_view path;  //!< relative to the source root with forward slashes, e.g. "library/primitives/box.glsl"
   std::string_view text;
};

/// \brief returns every embedded file.
const std::vector<EmbeddedFile>& embeddedFiles();

/// \brief returns the text of one embedded file in the form asked for, or an empty string when it does not exist.
std::string embeddedText(std::string_view path, ShaderForm form = ShaderForm::Isoform);

#endif  // EMBEDDEDFILES_H
