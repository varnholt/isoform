#include <filesystem>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/scenejson.h"
#include "core/shaderform.h"
#include "core/shadergenerator.h"
#include "shadertesthelpers.h"

TEST_CASE(shaderFormKeepsOtherConditionsInsideASection)
{
   const std::string text =
      "start\n#ifdef SHADERTOY_EXPORT\nexport\n#ifdef OTHER\ninside\n#else\nor\n#endif\n#else\nown\n#endif\n#ifdef OTHER\nboth\n#endif\n";
   CHECK(shaderForm(text, ShaderForm::Isoform) == "start\nown\n#ifdef OTHER\nboth\n#endif\n");
   CHECK(shaderForm(text, ShaderForm::Shadertoy) == "start\nexport\n#ifdef OTHER\ninside\n#else\nor\n#endif\n#ifdef OTHER\nboth\n#endif\n");
}

// The dumped code shows whether a change to the generator or to a shader reaches the live view and the path tracer:
// run this with SHADER_DUMP_DIR set before and after the change and compare the two folders.
TEST_CASE(liveCodeOfEveryExampleIsComplete)
{
   if (!std::filesystem::exists(EXAMPLES_FOLDER))
   {
      return;  // the browser build sees no files of this computer
   }
   const auto library = embeddedLibrary();
   for (const auto& entry : std::filesystem::directory_iterator(EXAMPLES_FOLDER))
   {
      if (entry.path().extension() != ".isoform")
      {
         continue;
      }
      Scene scene;
      std::string error;
      CHECK(loadScene(entry.path(), library, scene, error));
      const auto live = generateSceneCode(scene, library, ParameterBinding::Live);
      CHECK(live.errors.empty());
      dumpForValidation("example_" + entry.path().stem().string() + ".frag", live.code + "\n" + embeddedText("shaders/shading.glsl"));
   }
}
