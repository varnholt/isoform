#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/surfacecheck.h"
#include "core/surfacemap.h"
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
   dumpForValidation(
      "surface_check_live.frag", check.code + "\n" + embeddedText("shaders/lighting.glsl") + "\n" + embeddedText("shaders/shading.glsl")
   );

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

TEST_CASE(surfaceMapLaysOutCoordinatesOnlyWhereTheyAreRead)
{
   const auto library = embeddedLibrary();
   Scene scene;
   // a box gives no coordinates of its own; a Surface Map in Box mode gives it some
   SceneObject& box = *scene.find(addShape(scene, library, "box"));
   auto map = NodeInstance::fromType(*library.find("surface_map"));
   map.values[static_cast<std::size_t>(library.find("surface_map")->parameterIndex("mode"))] = glm::vec3(2.0f);
   box.modifiers = {map};
   const auto check = generateSurfaceCheckCode(scene, library);
   CHECK(check.errors.empty());
   CHECK(contains(check.code, "mod_surface_map_coordinates(q, noSurfaceCoordinates()"));
   dumpForValidation(
      "surface_map_check.frag", check.code + "\n" + embeddedText("shaders/lighting.glsl") + "\n" + embeddedText("shaders/shading.glsl")
   );

   // nothing reads them in the shaded code, so the map leaves it as it was without one
   Scene plain;
   addShape(plain, library, "box");
   const auto with_map = generateSceneCode(scene, library, ParameterBinding::Baked);
   CHECK(with_map.errors.empty());
   CHECK(!contains(with_map.code, "surface_map"));
   CHECK(with_map.code == generateSceneCode(plain, library, ParameterBinding::Baked).code);
}

TEST_CASE(surfacePartFixesRoundTripAndOnlyAddCodeWhenSet)
{
   const auto library = embeddedLibrary();
   Scene scene;
   SceneObject& sphere = *scene.find(addShape(scene, library, "sphere"));
   sphere.modifiers = {NodeInstance::fromType(*library.find("surface_map"))};
   const auto without_fixes = generateSurfaceCheckCode(scene, library).code;
   CHECK(!contains(without_fixes, "surfaceFixPart"));

   SurfacePartFix& fix = surfacemap::partFix(sphere.modifiers.front(), 2);
   fix.reversed = true;
   fix.seam_turn_degrees = 45.0f;
   CHECK(&surfacemap::partFix(sphere.modifiers.front(), 2) == &fix);  // one fix per part

   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const auto& fixes = loaded.find(sphere.id)->modifiers.front().part_fixes;
   CHECK((fixes.size() == 1) && (fixes.front() == fix));

   // fixes are values of the live code: dragging one keeps the code, so the viewport does not rebuild it
   const auto with_fix = generateSurfaceCheckCode(scene, library);
   CHECK(with_fix.errors.empty());
   CHECK(contains(with_fix.code, "surfaceFixPart(mod_surface_map_coordinates("));
   fix.seam_turn_degrees = 90.0f;
   CHECK(generateSurfaceCheckCode(scene, library).code == with_fix.code);
   dumpForValidation(
      "surface_part_fixes.frag", with_fix.code + "\n" + embeddedText("shaders/lighting.glsl") + "\n" + embeddedText("shaders/shading.glsl")
   );

   // a scene file from before part fixes loads without any
   auto old_file = sceneToJson(scene, library);
   std::size_t erased = 0;
   for (auto& object : old_file["objects"])
   {
      for (auto& modifier : object["modifiers"])
      {
         erased += modifier.erase("part_fixes");
      }
   }
   CHECK(erased == 1);
   CHECK(sceneFromJson(old_file, library, loaded, error));
   CHECK(loaded.find(sphere.id)->modifiers.front().part_fixes.empty());
}
