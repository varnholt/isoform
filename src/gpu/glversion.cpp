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
#ifdef __APPLE__
   // macOS offers nothing newer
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

void forcePortable()
{
#ifdef _WIN32
   _putenv_s(environment_variable, portable_value);
#else
   setenv(environment_variable, portable_value, 1);
#endif
}
}  // namespace glversion
