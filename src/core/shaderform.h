#ifndef SHADERFORM_H
#define SHADERFORM_H

#include <string>
#include <string_view>

/// \brief some shader files hold a second form of their code for the Shadertoy export: it gives the same picture with far
/// fewer calls of map(), so a graphics driver builds it much faster. Lines from `#ifdef SHADERTOY_EXPORT` or `#ifndef
/// SHADERTOY_EXPORT` to their #endif belong to one form only.
enum class ShaderForm
{
   Isoform,  //!< what isoform itself draws and measures with: never sees the lines for the export
   Shadertoy,
};

/// \brief leaves out the lines of the other form, and the lines that mark them.
std::string shaderForm(std::string_view text, ShaderForm form);

#endif  // SHADERFORM_H
