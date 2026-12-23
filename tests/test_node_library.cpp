#include <algorithm>
#include <limits>
#include <string>
#include <vector>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/nodelibrary.h"

namespace
{
constexpr auto library_prefix = "library/";

NodeLibrary loadedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}

bool parsesWithError(const std::string& text, NodeKind kind, const std::string& expected_part)
{
   std::string error;
   const auto type = parseNodeType(text, kind, "test.glsl", error);
   return !type && (error.find(expected_part) != std::string::npos) && (error.find("test.glsl") != std::string::npos);
}
}  // namespace

TEST_CASE(embeddedLibraryParsesWithoutErrors)
{
   NodeLibrary library;
   const auto errors = library.loadEmbedded();
   for (const auto& error : errors)
   {
      std::printf("  %s\n", error.c_str());
   }
   CHECK(errors.empty());

   auto library_file_count = 0u;
   for (const auto& file : embeddedFiles())
   {
      library_file_count += file.path.starts_with(library_prefix) ? 1 : 0;
   }
   const auto loaded_count = library.ofKind(NodeKind::Primitive).size() + library.ofKind(NodeKind::Modifier).size() +
                             library.ofKind(NodeKind::Operation).size() + library.ofKind(NodeKind::Profile).size() +
                             library.ofKind(NodeKind::Material).size() + library.ofKind(NodeKind::Mask).size();
   CHECK(library_file_count > 0);
   CHECK(loaded_count == library_file_count);
}

TEST_CASE(boxHasTheParametersOf3dsMax)
{
   const auto library = loadedLibrary();
   const auto* box = library.find("box");
   CHECK(box != nullptr);
   if (box == nullptr)
   {
      return;
   }
   CHECK(box->name == "Box");
   CHECK(box->category == "Standard Primitives");
   CHECK(box->kind == NodeKind::Primitive);
   CHECK(box->has_sdf);
   CHECK(box->parameters.size() == 3);
   CHECK(box->parameterIndex("box_length") == 0);
   CHECK(box->parameterIndex("width") == 1);
   CHECK(box->parameterIndex("height") == 2);
   CHECK(box->parameterIndex("missing") == -1);

   const auto& length = box->parameters[0];
   CHECK(length.type == ParameterType::Float);
   CHECK(length.unit == ParameterUnit::Length);
   CHECK(length.default_value.x == 20.0f);
   CHECK(length.min_value == 0.0f);
   CHECK(length.label == "Length");
   CHECK(box->code.find("float sdf(vec3 p)") != std::string::npos);
   CHECK(box->code.find("@node") == std::string::npos);
}

TEST_CASE(primitivesAreListedIn3dsMaxOrder)
{
   const auto library = loadedLibrary();
   std::vector<std::string> ids;
   for (const auto* type : library.ofKind(NodeKind::Primitive))
   {
      ids.push_back(type->id);
   }
   const std::vector<std::string> standard{"box", "cone", "sphere", "cylinder", "tube", "torus", "pyramid"};
   CHECK(ids.size() > standard.size());
   CHECK(std::equal(standard.begin(), standard.end(), ids.begin()));
   CHECK(ids[standard.size()] == "octahedron");
}

TEST_CASE(creationStepsFollow3dsMax)
{
   const auto library = loadedLibrary();
   const auto* cone = library.find("cone");
   CHECK((cone != nullptr) && (cone->creation.size() == 3));
   if ((cone == nullptr) || (cone->creation.size() != 3))
   {
      return;
   }
   CHECK(cone->creation[0].kind == CreationStepKind::Radius);
   CHECK(cone->creation[0].targets.front().parameter == cone->parameterIndex("radius1"));
   CHECK(cone->creation[1].kind == CreationStepKind::Height);
   CHECK(cone->creation[2].kind == CreationStepKind::Radius);
   CHECK(cone->creation[2].targets.front().parameter == cone->parameterIndex("radius2"));

   const auto* box = library.find("box");
   CHECK((box != nullptr) && (box->creation.front().kind == CreationStepKind::Base));
   CHECK((box != nullptr) && (box->creation.front().second_targets.front().parameter == box->parameterIndex("box_length")));

   for (const auto* type : library.ofKind(NodeKind::Primitive))
   {
      if ((type->category == "Standard Primitives") || (type->category == "Extended Primitives"))
      {
         CHECK(!type->creation.empty());
      }
   }
}

TEST_CASE(creationStepsAreChecked)
{
   const std::string node =
      "// @node thing\n// @param size vec3 length 1 2 3\n// @param wall float length 1\n"
      "// @param flag bool scalar 0\n";
   const std::string code = "float sdf(vec3 p) { return 0.0; }\n";
   const auto parse = [&](const std::string& create, std::string& error)
   { return parseNodeType(node + "// @create " + create + "\n" + code, NodeKind::Primitive, "test", error); };
   std::string error;
   const auto good = parse("base(size.x, size.y) height(size.z) length(wall/size.z)", error);
   CHECK(good.has_value());
   CHECK(good.has_value() && (good->creation.size() == 3) && (good->creation[0].second_targets.front().component == 1));
   CHECK(good.has_value() && (good->creation[2].targets.size() == 2));
   CHECK(!parse("height(wall)", error).has_value());
   CHECK(error.find("must start") != std::string::npos);
   CHECK(!parse("radius(nothing)", error).has_value());
}

TEST_CASE(labelsAndUnitsComeFromTheHeader)
{
   const auto library = loadedLibrary();
   const auto* torus = library.find("torus");
   CHECK((torus != nullptr) && (torus->parameters[0].label == "Radius 1"));

   const auto* twist = library.find("twist");
   CHECK((twist != nullptr) && (twist->parameters[0].unit == ParameterUnit::Angle));
   CHECK((twist != nullptr) && twist->has_warp && twist->has_adjust);

   const auto* cone = library.find("cone");
   CHECK((cone != nullptr) && (cone->parameters[0].label == "Radius 1"));

   const auto* mirror = library.find("mirror");
   CHECK((mirror != nullptr) && (mirror->parameters[0].type == ParameterType::Bool));
}

TEST_CASE(iconComesFromTheHeader)
{
   const std::string warp = "vec3 warp(vec3 p) { return p; }\n";
   std::string error;
   const auto with_icon = parseNodeType("// @node a\n// @icon twist\n" + warp, NodeKind::Modifier, "test.glsl", error);
   CHECK(with_icon && (with_icon->icon == "twist"));
   const auto without_icon = parseNodeType("// @node a\n" + warp, NodeKind::Modifier, "test.glsl", error);
   CHECK(without_icon && without_icon->icon.empty());
   CHECK(parsesWithError("// @node a\n// @icon two words\n" + warp, NodeKind::Modifier, "@icon"));
}

TEST_CASE(operationsAreFoundPerMode)
{
   const auto library = loadedLibrary();
   for (const auto mode : {BooleanMode::Union, BooleanMode::Subtract, BooleanMode::Intersect})
   {
      const auto operations = library.operationsFor(mode);
      CHECK(operations.size() == 3);
      CHECK(!operations.empty() && (operations.front()->blend == "sharp"));
      CHECK(library.findOperation(mode, "smooth") != nullptr);
      CHECK(library.findOperation(mode, "chamfer") != nullptr);
   }
   const auto* smooth_union = library.findOperation(BooleanMode::Union, "smooth");
   CHECK((smooth_union != nullptr) && (smooth_union->id == "union_smooth") && smooth_union->has_weight);
   CHECK(library.findOperation(BooleanMode::Union, "wobbly") == nullptr);
}

TEST_CASE(laterNodeReplacesEarlierOne)
{
   auto library = loadedLibrary();
   std::string error;
   auto type = parseNodeType(
      "// @node sphere\n// @param r float length 3\nfloat sdf(vec3 p) { return length(p) - r; }\n", NodeKind::Primitive, "user", error
   );
   CHECK(type.has_value());
   library.add(*type);
   const auto* sphere = library.find("sphere");
   CHECK((sphere != nullptr) && (sphere->name == "sphere") && (sphere->origin == "user"));
}

TEST_CASE(parameterDefaults)
{
   std::string error;
   const auto type = parseNodeType(
      "// @node thing\n// @param wall_thickness float length 2 min=0.5 max=4 step=0.25\n// @param flag bool scalar 1 label=\"Is it "
      "on\"\nfloat "
      "sdf(vec3 p)\n{\n   return 0.0;\n}\n",
      NodeKind::Primitive,
      "test.glsl",
      error
   );
   CHECK(type.has_value());
   if (!type)
   {
      return;
   }
   CHECK(type->name == "thing");
   CHECK(type->parameters[0].label == "Wall thickness");
   CHECK(type->parameters[0].min_value == 0.5f);
   CHECK(type->parameters[0].max_value == 4.0f);
   CHECK(type->parameters[0].step == 0.25f);
   CHECK(type->parameters[1].label == "Is it on");
   CHECK(clampToSpec(type->parameters[0], glm::vec3(9.0f)) == glm::vec3(4.0f, 0.0f, 0.0f));
   CHECK(clampToSpec(type->parameters[1], glm::vec3(0.7f)) == glm::vec3(1.0f, 0.0f, 0.0f));
}

TEST_CASE(choicesNameTheValuesOfACount)
{
   const auto parse = [](const std::string& parameter)
   {
      std::string error;
      return parseNodeType(
         "// @node thing\n// @param " + parameter + "\nfloat sdf(vec3 p)\n{\n   return 0.0;\n}\n", NodeKind::Primitive, "test.glsl", error
      );
   };
   const auto type = parse("kind float count 1 choices=Value|Gradient|Cells");
   CHECK(type.has_value());
   if (!type)
   {
      return;
   }
   const auto& kind = type->parameters[0];
   CHECK((kind.choices == std::vector<std::string>{"Value", "Gradient", "Cells"}));
   CHECK(clampToSpec(kind, glm::vec3(7.0f)).x == 2.0f);
   CHECK(!parse("size float length 1 choices=Small|Large").has_value());
   CHECK(!parse("kind float count 0 choices=One||Three").has_value());
}

TEST_CASE(stepSizeFollowsUnitAndSnap)
{
   const float none = std::numeric_limits<float>::infinity();
   const StepSnap off;
   const StepSnap snap{5.0f, 15.0f};
   CHECK(stepSize(ParameterUnit::Length, 0.0f, none, 0.0f, off) == 1.0f);
   CHECK(stepSize(ParameterUnit::Length, 0.0f, none, 0.0f, snap) == 5.0f);
   CHECK(stepSize(ParameterUnit::Length, 0.0f, none, 0.25f, snap) == 0.25f);
   CHECK(stepSize(ParameterUnit::Angle, -none, none, 0.0f, off) == 1.0f);
   CHECK(stepSize(ParameterUnit::Angle, -none, none, 0.0f, snap) == 15.0f);
   CHECK(stepSize(ParameterUnit::Count, 1.0f, 64.0f, 0.0f, snap) == 1.0f);
   CHECK(stepSize(ParameterUnit::Scalar, 0.0f, 1.0f, 0.0f, off) == 0.05f);
   CHECK(stepSize(ParameterUnit::Scalar, 0.0f, none, 0.0f, off) == 0.1f);
}

TEST_CASE(headerErrorsAreReported)
{
   const std::string sdf = "float sdf(vec3 p) { return 0.0; }\n";
   CHECK(parsesWithError(sdf, NodeKind::Primitive, "@node"));
   CHECK(parsesWithError("// @node a\n// @param x vec4 length 1\n" + sdf, NodeKind::Primitive, "vec4"));
   CHECK(parsesWithError("// @node a\n// @param x float inches 1\n" + sdf, NodeKind::Primitive, "inches"));
   CHECK(parsesWithError("// @node a\n// @param x vec3 length 1 2\n" + sdf, NodeKind::Primitive, "needs 3"));
   CHECK(parsesWithError("// @node a\n// @param x float length one\n" + sdf, NodeKind::Primitive, "not a number"));
   CHECK(parsesWithError("// @node a\n// @param x float length 1 label=\"open\n" + sdf, NodeKind::Primitive, "quote"));
   CHECK(parsesWithError("// @node a\n// @param x float length 1\n// @param x float length 1\n" + sdf, NodeKind::Primitive, "twice"));
   CHECK(parsesWithError("// @node a\n// @colour red\n" + sdf, NodeKind::Primitive, "@colour"));
   CHECK(parsesWithError("// @node a\n// @param x float length 1 min=2 max=1\n" + sdf, NodeKind::Primitive, "min"));
   CHECK(parsesWithError("// @node a\nfloat other(vec3 p) { return sdf(p); }\n", NodeKind::Primitive, "sdf"));
   CHECK(parsesWithError("// @node a\n" + sdf, NodeKind::Modifier, "warp"));
   CHECK(parsesWithError("// @node a\nfloat combine(float a, float b) { return a; }\n", NodeKind::Operation, "@mode"));
   CHECK(parsesWithError("// @node a\n// @mode union\n" + sdf, NodeKind::Operation, "combine"));
   CHECK(parsesWithError("// @node a\n// @mode merge\nfloat combine(float a, float b) { return a; }\n", NodeKind::Operation, "merge"));
}

TEST_CASE(errorsNameTheLine)
{
   std::string error;
   const auto type = parseNodeType("// @node a\n// @name A\n// @param x float length\n", NodeKind::Primitive, "my/file.glsl", error);
   CHECK(!type);
   CHECK(error.find("my/file.glsl:3:") == 0);
}

TEST_CASE(windowsLineEndingsParse)
{
   std::string error;
   const auto type = parseNodeType(
      "// @node a\r\n// @name Thing A\r\nfloat sdf(vec3 p)\r\n{\r\n   return 0.0;\r\n}\r\n", NodeKind::Primitive, "crlf", error
   );
   CHECK(type.has_value());
   CHECK(type && (type->name == "Thing A"));
}
