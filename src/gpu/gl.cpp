#include "gpu/gl.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#define GL_DEFINE_FUNCTION(return_type, name, parameters) PFN_##name name = nullptr;
GL_FUNCTION_LIST(GL_DEFINE_FUNCTION)
#undef GL_DEFINE_FUNCTION

bool loadGlFunctions(std::string& missing)
{
   missing.clear();

#define GL_LOAD_FUNCTION(return_type, name, parameters)            \
   name = reinterpret_cast<PFN_##name>(glfwGetProcAddress(#name)); \
   if (name == nullptr)                                            \
   {                                                               \
      missing += missing.empty() ? #name : ", " #name;             \
   }
   GL_FUNCTION_LIST(GL_LOAD_FUNCTION)
#undef GL_LOAD_FUNCTION

   return missing.empty();
}
