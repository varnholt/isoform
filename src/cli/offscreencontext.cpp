#include "cli/offscreencontext.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "gpu/gl.h"

namespace
{
constexpr int gl_major = 4;
constexpr int gl_minor = 5;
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
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, gl_major);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, gl_minor);
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
   // after a driver reset the context reports it (glGetGraphicsResetStatus) instead of the process being ended
   glfwWindowHint(GLFW_CONTEXT_ROBUSTNESS, GLFW_LOSE_CONTEXT_ON_RESET);
   _window = glfwCreateWindow(window_size, window_size, "isoform_cli", nullptr, nullptr);
   if (_window == nullptr)
   {
      error = "no OpenGL " + std::to_string(gl_major) + "." + std::to_string(gl_minor) + " core context";
      return false;
   }
   glfwMakeContextCurrent(_window);

   std::string missing;
   if (!loadGlFunctions(missing))
   {
      error = "missing OpenGL functions: " + missing;
      return false;
   }
   return true;
}
