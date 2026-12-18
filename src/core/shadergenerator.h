#ifndef SHADERGENERATOR_H
#define SHADERGENERATOR_H

#include <string>
#include <vector>

#include "core/scene.h"

/// \brief how parameter values get into the generated code.
enum class ParameterBinding
{
   Live,   //!< values are read from P[i] in the shader storage buffer at binding 0; only a change of structure needs a recompile
   Baked,  //!< values are written into the code as literals (Shadertoy, files)
};

/// \brief GLSL for one scene.
///
/// The code defines, in this order:
///   - in Live mode: `layout(std430, binding = 0) readonly buffer SceneParameters { float P[]; };`
///   - `struct Surface { float distance; vec3 color; float roughness; float metallic; float object_id; };`
///   - the library functions the scene uses, renamed per node type
///   - one distance function and one surface function per visible object
///   - `float map(vec3 p)`: signed distance in millimetres at a world point (Z is up)
///   - `Surface mapSurface(vec3 p)`: distance plus the material and the id of the object whose surface is nearest
/// An empty scene maps to a large positive distance (1e9) and object id -1.
/// The code has no #version line, so it can be placed into a viewport shader, a compute shader or a Shadertoy tab.
/// Baked code is valid GLSL ES 3.00 and GLSL 4.50.
struct GeneratedScene
{
   std::string code;
   std::vector<float> parameters;    //!< Live mode: the contents of P[]; empty in Baked mode
   std::vector<std::string> errors;  //!< unknown node types and similar; the affected objects are left out
};

/// \brief builds the GLSL for the visible part of a scene.
GeneratedScene generateSceneCode(const Scene& scene, const NodeLibrary& library, ParameterBinding binding);

#endif  // SHADERGENERATOR_H
