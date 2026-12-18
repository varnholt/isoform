#ifndef OFFSCREENCONTEXT_H
#define OFFSCREENCONTEXT_H

#include <string>

struct GLFWwindow;

/// \brief an OpenGL 4.5 core context on a hidden window, for drawing without showing anything.
class OffscreenContext
{
public:
   OffscreenContext() = default;
   ~OffscreenContext();
   OffscreenContext(const OffscreenContext&) = delete;
   OffscreenContext& operator=(const OffscreenContext&) = delete;

   /// \brief creates the context, makes it current and loads the GL functions.
   bool create(std::string& error);

private:
   GLFWwindow* _window = nullptr;
   bool _glfw_started = false;
};

#endif  // OFFSCREENCONTEXT_H
