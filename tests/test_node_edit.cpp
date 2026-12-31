#include <string>

#include "check.h"
#include "core/nodeedit.h"
#include "core/nodefile.h"

namespace
{
NodeLibrary loadedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}
}  // namespace

TEST_CASE(renamingAParameterChangesTheCodeToo)
{
   const auto library = loadedLibrary();
   auto box = *library.find("box");
   nodeedit::renameParameter(box, box.parameterIndex("width"), "breadth");
   CHECK(box.code.find("vec3(breadth, box_length, height)") != std::string::npos);
   CHECK(box.code.find("width along X") == std::string::npos);  // the comment follows
   CHECK(nodefile::problem(box).empty());
   CHECK(nodefile::write(box).find("base(breadth, box_length)") != std::string::npos);
   // a member after a dot is something else
   box.code = "float sdf(vec3 p) { return p.x + x; }\n";
   box.parameters = {box.parameters[0]};
   box.creation.clear();
   box.parameters[0].name = "x";
   nodeedit::renameParameter(box, 0, "far_side");
   CHECK(box.code == "float sdf(vec3 p) { return p.x + far_side; }\n");
}

TEST_CASE(parameterNamesThatBreakTheCodeAreRefused)
{
   const auto library = loadedLibrary();
   const auto& box = *library.find("box");
   for (const char* name : {"", "2d", "a b", "a__b", "gl_x", "length", "float", "p", "width", "min"})
   {
      CHECK(!nodeedit::parameterNameProblem(box, name).empty());
   }
   CHECK(nodeedit::parameterNameProblem(box, "wall").empty());
   // q is a variable in the box's code: a renamed parameter would clash with it
   CHECK(!nodeedit::parameterNameProblem(box, "q", 0).empty());
   CHECK(nodeedit::parameterNameProblem(box, box.parameters[0].name, 0).empty());
}

TEST_CASE(drawingStepsFollowTheirParameters)
{
   const auto library = loadedLibrary();
   auto box = *library.find("box");  // base(width, box_length) height(height)
   nodeedit::moveParameter(box, 2, 0);
   CHECK(box.parameters[0].name == "height");
   CHECK(nodefile::write(box).find("@create base(width, box_length) height(height)") != std::string::npos);
   nodeedit::removeParameter(box, box.parameterIndex("height"));
   CHECK(nodefile::write(box).find("@create base(width, box_length)\n") != std::string::npos);
   // half a base cannot be drawn
   nodeedit::removeParameter(box, box.parameterIndex("width"));
   CHECK(box.creation.empty());
   for (const auto& entry : nodeedit::parameterTemplates())
   {
      nodeedit::addParameter(box, entry.spec, "new_" + std::to_string(box.parameters.size()));
   }
   CHECK(box.parameters.back().label.starts_with("New "));
   CHECK(nodefile::problem(box).empty());
}

TEST_CASE(compilerMessagesNameTheUsersLines)
{
   using nodeedit::compileMessages;
   const auto nvidia = compileMessages(
      "fragment shader:\n77(4) : warning C7050: \"q\" might be used before being initialized\n"
      "77(3) : error C1008: undefined variable \"primitive_draft_radius\"\n0(912) : error C0000: more\n",
      "draft"
   );
   CHECK((nvidia.size() == 1) && (nvidia[0].line == 3) && (nvidia[0].text == "undefined variable \"radius\""));
   const auto mesa = compileMessages("77:12(9): error: `foo' undeclared\n", "draft");
   CHECK((mesa.size() == 1) && (mesa[0].line == 12) && (mesa[0].text == "`foo' undeclared"));
   const auto amd =
      compileMessages("ERROR: 77:7: error(#143) Undeclared identifier: foo\nERROR: error(#273) 1 compilation errors\n", "draft");
   CHECK((amd.size() == 1) && (amd[0].line == 7) && (amd[0].text == "Undeclared identifier: foo"));
   const auto elsewhere = compileMessages("0(5) : error C1115: unable to find compatible function\n", "draft");
   CHECK((elsewhere.size() == 1) && (elsewhere[0].line == 0) && elsewhere[0].text.starts_with("unable"));
   CHECK(compileMessages("", "draft").empty());
}

TEST_CASE(lineMarksStayBetweenFunctions)
{
   const std::string code = "#define A(x) \\\n   (x)\n/* a\n b */\nfloat sdf(vec3 p)\n{\n   return A(\n      p.x);\n}\nfloat b;\n";
   const std::string marked = nodeedit::withLineMarks(code);
   CHECK(marked.starts_with(
      "#line 1 77\n#define A(x) \\\n   (x)\n#line 3 77\n/* a\n b */\n#line 5 77\nfloat sdf(vec3 p)\n#line 6 77\n{\n   ret"
   ));
   CHECK(marked.find("p.x);\n}\n#line 10 77\nfloat b;\n#line 1 0\n") != std::string::npos);
}

TEST_CASE(sceneValuesStayWithTheirParameters)
{
   const auto library = loadedLibrary();
   const auto& box = *library.find("box");
   Scene scene;
   auto group = scene.makeGroup("group", *library.find("union"));
   auto shape = scene.makeShape(box, *library.find("union"));
   shape.shape.values = {{1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}};
   const int id = shape.id;
   group.children.push_back(shape);
   scene.insert(group, 0, 0);
   CHECK(nodeedit::isUsed(scene, "box"));
   CHECK(!nodeedit::isUsed(scene, "sphere"));

   auto changed = box;  // box_length width height
   nodeedit::moveParameter(changed, 2, 0);
   nodeedit::removeParameter(changed, changed.parameterIndex("width"));
   nodeedit::addParameter(changed, nodeedit::parameterTemplates().front().spec, "wall");
   nodeedit::addParameter(changed, nodeedit::parameterTemplates().front().spec, "gap");
   nodeedit::matchParameters(scene, box, changed);
   const auto& values = scene.find(id)->shape.values;  // height box_length wall gap
   CHECK((values.size() == 4) && (values[0].x == 3.0f) && (values[1].x == 1.0f) && (values[2].x == 10.0f));

   auto renamed = changed;
   nodeedit::renameParameter(renamed, 0, "tallness");
   nodeedit::matchParameters(scene, changed, renamed);
   CHECK(scene.find(id)->shape.values[0].x == 3.0f);
}
