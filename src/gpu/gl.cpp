#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glversion.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/html5_webgl.h>
#endif

#include <cstdlib>
#include <string_view>
#include <utility>

namespace glfunctions
{
#define GL_DEFINE_FUNCTION(return_type, name, parameters) PFN_##name name = nullptr;
GL_FUNCTION_LIST(GL_DEFINE_FUNCTION)
#undef GL_DEFINE_FUNCTION
}  // namespace glfunctions

namespace
{
// lets the driver use as many threads as it likes
constexpr GLuint any_thread_count = 0xFFFFFFFF;

using PFN_glMaxShaderCompilerThreads = void(GL_LOADER_CALL*)(GLuint count);

bool parallel_shader_compile = false;

// turns on GL_KHR_parallel_shader_compile, or its older ARB form, when the driver has it
bool enableParallelShaderCompile()
{
#ifdef __EMSCRIPTEN__
   // browsers build shaders in the background anyway; the extension only adds the "is it done?" query
   return emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(), "KHR_parallel_shader_compile");
#else
   for (const auto& [extension, function] :
        {std::pair{"GL_KHR_parallel_shader_compile", "glMaxShaderCompilerThreadsKHR"},
         std::pair{"GL_ARB_parallel_shader_compile", "glMaxShaderCompilerThreadsARB"}})
   {
      if (glfwExtensionSupported(extension) == GLFW_FALSE)
      {
         continue;
      }
      if (const auto set_threads = reinterpret_cast<PFN_glMaxShaderCompilerThreads>(glfwGetProcAddress(function)))
      {
         set_threads(any_thread_count);
         return true;
      }
   }
   return false;
#endif
}
}  // namespace

bool loadGlFunctions(std::string& missing)
{
   missing.clear();
   // Shared editor contexts use the same dispatch table. Never rewrite it while a compiler thread is using it.
   static bool loaded = false;
   if (loaded)
   {
      return true;
   }

#define GL_LOAD_FUNCTION(return_type, name, parameters) name = reinterpret_cast<PFN_##name>(glfwGetProcAddress(#name));
   GL_FUNCTION_LIST(GL_LOAD_FUNCTION)
#undef GL_LOAD_FUNCTION
   // the 4.1 path replaces the newer functions with its own, also where the driver has them, so a desktop GPU runs
   // the same code as a Mac
   if (glversion::isPortable() && !glportable::install(missing))
   {
      return false;
   }
#define GL_CHECK_FUNCTION(return_type, name, parameters) \
   if (name == nullptr)                                  \
   {                                                     \
      missing += missing.empty() ? #name : ", " #name;   \
   }
   GL_FUNCTION_LIST(GL_CHECK_FUNCTION)
#undef GL_CHECK_FUNCTION

   // Allow the editor snapshot harness to exercise the fallback even on a native driver.
   const auto* force_worker = std::getenv("ISOFORM_FORCE_SHADER_WORKER");
   parallel_shader_compile = (!force_worker || std::string_view(force_worker) != "1") && enableParallelShaderCompile();
   loaded = missing.empty();
   return loaded;
}

bool hasParallelShaderCompile()
{
   return parallel_shader_compile;
}
