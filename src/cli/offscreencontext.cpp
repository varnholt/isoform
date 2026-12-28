#include "cli/offscreencontext.h"
#include "gpu/glversion.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/filepaths.h"
#include "gpu/gl.h"
#include "gpu/programbinarycache.h"

namespace
{
const char* const shader_cache_folder = "shader_cache";
constexpr int window_size = 64;  // never shown; the renderer draws into its own framebuffers
}  // namespace

OffscreenContext::~OffscreenContext()
{
   if (_window != nullptr)
   {
      glfwDestroyWindow(_window);
   }
   if (_glfw_started)
   {
      glfwTerminate();
   }
}

bool OffscreenContext::create(std::string& error)
{
   if (glfwInit() == GLFW_FALSE)
   {
      error = "GLFW could not start";
      return false;
   }
   _glfw_started = true;
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, glversion::major());
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, glversion::minor());
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
   // after a driver reset the context reports it (glGetGraphicsResetStatus) instead of the process being ended
   glfwWindowHint(GLFW_CONTEXT_ROBUSTNESS, GLFW_LOSE_CONTEXT_ON_RESET);
   _window = glfwCreateWindow(window_size, window_size, "isoform_cli", nullptr, nullptr);
   if (_window == nullptr)
   {
      error = "no OpenGL " + std::to_string(glversion::major()) + "." + std::to_string(glversion::minor()) + " core context";
      return false;
   }
   glfwMakeContextCurrent(_window);

   std::string missing;
   if (!loadGlFunctions(missing))
   {
      error = "missing OpenGL functions: " + missing;
      return false;
   }
   programbinarycache::open(programFolder() / shader_cache_folder);
   return true;
}
