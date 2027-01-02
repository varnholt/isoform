// Checks the GPU part without the editor: renders a test scene to BMP files, samples and meshes its volume, and
// compiles the Shadertoy export. Usage: gpu_check [output folder]

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "gpu/glversion.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/embeddedfiles.h"
#include "core/nodelibrary.h"
#include "gpu/checks/boundschecks.h"
#include "gpu/checks/checkcommon.h"
#include "gpu/checks/materialchecks.h"
#include "gpu/checks/meshchecks.h"
#include "gpu/checks/sculptchecks.h"
#include "gpu/checks/viewportchecks.h"
#include "gpu/checks/workerchecks.h"
#include "gpu/gl.h"

namespace
{

struct Check
{
   const char* name;
   bool (*run)(const gpucheck::CheckContext& context);
   bool needs_compute = false;  //!< skipped on the OpenGL 4.1 path, which has no compute shaders or buffer writes
};

constexpr Check checks[] = {
   {"Worker compile", gpucheck::checkWorker, true},
   {"Worker cancellation", gpucheck::checkCancelledWorker, true},
   {"Bounds worker", gpucheck::checkBoundsWorker},
   {"Library compiles", gpucheck::checkLibraryCompiles},
   {"Viewport", gpucheck::checkViewport},
   {"Shading failures", gpucheck::checkShadingFailures, true},
   {"Glass grid", gpucheck::checkGlassGrid},
   {"Volume slabs", gpucheck::checkVolumeSlabs},
   {"Mesh", gpucheck::checkMesh},
   {"Shadertoy", gpucheck::checkShadertoy},
   {"Twist bounds", gpucheck::checkTwistBounds},
   {"Culling", gpucheck::checkCulling},
   {"FieldDistances", gpucheck::checkFieldDistances},
   {"Cutter bounds", gpucheck::checkCutterBounds},
   {"Union bounds", gpucheck::checkUnionBounds},
   {"Bounds after a move", gpucheck::checkBoundsAfterMove},
   {"Bounds after a pose", gpucheck::checkBoundsAfterPose},
   {"Bounds around a gap", gpucheck::checkBoundsAroundGap},
   {"Bounds of a bent object far from the origin", gpucheck::checkBoundsOfFarBend},
   {"Relief sides", gpucheck::checkReliefSides},
   {"Measuring progress", gpucheck::checkMeasuringProgress},
   {"Material preview", gpucheck::checkMaterialPreview},
   {"Part pictures", gpucheck::checkPartPictures},
   {"Surface part fixes", gpucheck::checkSurfacePartFixes},
   {"Decal bake", gpucheck::checkDecalBake},
   {"Outline distances", gpucheck::checkOutlineDistances},
   {"Skeleton distances", gpucheck::checkSkeletonDistances},
   {"Sculpt conversion", gpucheck::checkSculptConversion},
};
}  // namespace

int main(int argc, char** argv)
{
   const std::filesystem::path folder = (argc > 1) ? std::filesystem::path(argv[1]) : std::filesystem::current_path();
   const std::string wanted = (argc > 2) ? argv[2] : "";  // runs only the checks whose name contains it

   if (glfwInit() == GLFW_FALSE)
   {
      std::printf("GLFW could not start\n");
      return EXIT_FAILURE;
   }
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, glversion::major());
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, glversion::minor());
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
   auto* window = glfwCreateWindow(gpucheck::image_width, gpucheck::image_height, "gpu check", nullptr, nullptr);
   if (window == nullptr)
   {
      std::printf("no OpenGL %d.%d core context\n", glversion::major(), glversion::minor());
      glfwTerminate();
      return EXIT_FAILURE;
   }
   glfwMakeContextCurrent(window);

   std::string missing;
   if (!loadGlFunctions(missing))
   {
      std::printf("missing OpenGL functions: %s\n", missing.c_str());
      return EXIT_FAILURE;
   }
   std::printf(
      "OpenGL: %s, %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), reinterpret_cast<const char*>(glGetString(GL_VERSION))
   );

   NodeLibrary library;
   for (const auto& message : library.loadEmbedded())
   {
      std::printf("library: %s\n", message.c_str());
   }
   const auto test = gpucheck::buildScene(library);
   const gpucheck::CheckContext context{test, library, folder};

   auto ok = true;
   for (const Check& check : checks)
   {
      if (std::string(check.name).find(wanted) == std::string::npos)
      {
         continue;
      }
      if (check.needs_compute && glversion::isPortable())
      {
         std::printf("%s skipped: needs OpenGL 4.3 or newer\n", check.name);
         continue;
      }
      const bool passed = check.run(context);
      std::printf("%s %s\n", check.name, passed ? "passed" : "failed");
      ok = ok && passed;
   }

   glfwDestroyWindow(window);
   glfwTerminate();
   std::printf("%s\n", ok ? "all checks ran" : "some checks failed");
   return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
