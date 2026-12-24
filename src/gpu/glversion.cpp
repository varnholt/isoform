#include "gpu/glversion.h"

#include <cstdlib>
#include <cstring>

namespace
{
constexpr auto environment_variable = "ISOFORM_GL";
constexpr auto portable_value = "41";
}  // namespace

namespace glversion
{
bool isPortable()
{
#if defined(__APPLE__) || defined(__EMSCRIPTEN__)
   // macOS offers nothing newer; WebGL 2 lacks the same parts
   return true;
#else
   static const bool portable = []
   {
      const auto* value = std::getenv(environment_variable);
      return (value != nullptr) && (std::strcmp(value, portable_value) == 0);
   }();
   return portable;
#endif
}

#ifdef __EMSCRIPTEN__
// WebGL 2 (OpenGL ES 3.0 with GLSL ES 3.00); GLFW in the browser takes the WebGL version as the major version
int major()
{
   return 2;
}

int minor()
{
   return 0;
}

const char* glslHeader()
{
   return "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp "
          "sampler3D;\n";
}

const char* imguiGlslVersion()
{
   return "#version 300 es";
}
#else
int major()
{
   return 4;
}

int minor()
{
   return isPortable() ? 1 : 5;
}

const char* glslHeader()
{
   return isPortable() ? "#version 410 core\n" : "#version 450\n";
}

const char* imguiGlslVersion()
{
   return isPortable() ? "#version 410 core" : "#version 450 core";
}
#endif

void forcePortable()
{
#ifdef _WIN32
   _putenv_s(environment_variable, portable_value);
#else
   setenv(environment_variable, portable_value, 1);
#endif
}
}  // namespace glversion
