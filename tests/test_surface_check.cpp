#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"
#include "core/surfacecheck.h"
#include "shadertesthelpers.h"

namespace
{
int addShape(Scene& scene, const NodeLibrary& library, const std::string& primitive)
{
   return scene.insert(
      scene.makeShape(*library.find(primitive), *library.find("union")), scene.root().id, static_cast<int>(scene.root().children.size())
   );
}

bool contains(const std::string& text, const std::string& part)
{
   return text.find(part) != std::string::npos;
}
}  // namespace

TEST_CASE(surfaceCheckLooksReturnTheShapesCoordinates)
{
   const auto library = embeddedLibrary();
   Scene scene;
   addShape(scene, library, "sphere");
   addShape(scene, library, "box");
   const auto check = generateSurfaceCheckCode(scene, library);
   CHECK(check.errors.empty());
   CHECK(contains(check.code, "#define SURFACE_CHECK"));
   // the sphere's look packs where its rows go; the box says nothing, which the checker draws grey
   CHECK(contains(check.code, "SurfaceCoordinates coordinates = prim_sphere_coordinates(q"));
   CHECK(contains(check.code, "SurfaceCoordinates coordinates = noSurfaceCoordinates()"));
   dumpForValidation("surface_check_live.frag", check.code + "\n" + embeddedText("shaders/shading.glsl"));

   // the shaded code stays as it was
   const auto shaded = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(!contains(shaded.code, "SURFACE_CHECK"));
   CHECK(!contains(shaded.code, "prim_sphere_coordinates(q"));
}

TEST_CASE(surfaceCheckSquaresAreRoundSizesThatSuitTheModel)
{
   // about two dozen squares across the model's box, rounded to 1, 2 or 5 times a power of ten
   CHECK(surfacecheck::squareSizeFor(Bounds{glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 130.0f)}) == 5.0f);
   CHECK(surfacecheck::squareSizeFor(Bounds{glm::vec3(0.0f), glm::vec3(2000.0f, 1000.0f, 1000.0f)}) == 100.0f);
   CHECK(surfacecheck::squareSizeFor(Bounds{glm::vec3(0.0f), glm::vec3(0.0f)}) > 0.0f);
}
