#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "core/nodefile.h"
#include "core/scene.h"
#include "core/shadergenerator.h"

namespace
{
NodeLibrary loadedLibrary()
{
   NodeLibrary library;
   library.loadEmbedded();
   return library;
}

bool sameParameter(const ParameterSpec& a, const ParameterSpec& b)
{
   return (a.name == b.name) && (a.label == b.label) && (a.type == b.type) && (a.unit == b.unit) && (a.default_value == b.default_value) &&
          (a.min_value == b.min_value) && (a.max_value == b.max_value) && (a.step == b.step) && (a.default_points == b.default_points) &&
          (a.default_balls == b.default_balls) && (a.choices == b.choices) && (a.default_text == b.default_text) &&
          (a.zero_name == b.zero_name);
}

bool sameTargets(const std::vector<ParameterTarget>& a, const std::vector<ParameterTarget>& b)
{
   return std::equal(
      a.begin(),
      a.end(),
      b.begin(),
      b.end(),
      [](const auto& x, const auto& y) { return (x.parameter == y.parameter) && (x.component == y.component); }
   );
}

bool sameStep(const CreationStep& a, const CreationStep& b)
{
   return (a.kind == b.kind) && sameTargets(a.targets, b.targets) && sameTargets(a.second_targets, b.second_targets);
}

bool sameNode(const NodeType& a, const NodeType& b)
{
   return (a.id == b.id) && (a.name == b.name) && (a.category == b.category) && (a.replaced_by == b.replaced_by) &&
          (a.retired == b.retired) && (a.tags == b.tags) && (a.cutter == b.cutter) && (a.order == b.order) && (a.hidden == b.hidden) &&
          (a.icon == b.icon) && (a.mode == b.mode) && (a.blend == b.blend) && (a.code == b.code) && (a.parent_space == b.parent_space) &&
          (a.bump.pattern == b.bump.pattern) && (a.bump.strength == b.bump.strength) && (a.bump.shade == b.bump.shade) &&
          (a.relief.strength == b.relief.strength) && (a.relief.detail == b.relief.detail) &&
          std::equal(a.parameters.begin(), a.parameters.end(), b.parameters.begin(), b.parameters.end(), sameParameter) &&
          std::equal(a.creation.begin(), a.creation.end(), b.creation.begin(), b.creation.end(), sameStep);
}

constexpr NodeKind all_kinds[] =
   {NodeKind::Primitive, NodeKind::Modifier, NodeKind::Operation, NodeKind::Profile, NodeKind::Material, NodeKind::Mask, NodeKind::Pattern};
}  // namespace

TEST_CASE(everyLibraryNodeSurvivesWriting)
{
   const auto library = loadedLibrary();
   for (const auto kind : all_kinds)
   {
      for (const auto* type : library.ofKind(kind))
      {
         std::string error;
         const auto read = parseNodeType(nodefile::write(*type), kind, "written", error);
         const bool same = read && sameNode(*type, *read);
         if (!same)
         {
            std::printf("  %s: %s\n", type->id.c_str(), error.c_str());
         }
         CHECK(same);
         CHECK(nodefile::problem(*type).empty());
      }
   }
}

TEST_CASE(idsComeFromNamesAndAreFree)
{
   const auto library = loadedLibrary();
   CHECK(nodefile::freeId("My Box 2", library) == "my_box_2");
   CHECK(nodefile::freeId("  A -- b!  ", library) == "a_b");
   CHECK(nodefile::freeId("Box", library) == "box_2");
   CHECK(nodefile::freeId("3 holes", library) == "my_3_holes");
   CHECK(nodefile::freeId("GL thing", library) == "my_gl_thing");
   CHECK(nodefile::freeId("\xC3\xBC", library) == "my_node");
}

TEST_CASE(copiesDoNotShareHelperNames)
{
   const auto library = loadedLibrary();
   const auto copy = nodefile::copyOf(*library.find("spur_gear"), "my_gear");
   CHECK(copy.code.find("float my_gear_spur_gear_half_tooth(") != std::string::npos);
   CHECK(copy.code.find(" spur_gear_half_tooth(") == std::string::npos);
   CHECK(copy.code.find("float sdf(vec3 p)") != std::string::npos);
   // constants and macros too, but not words in functions, members or parameters
   std::string error;
   const auto type = parseNodeType(
      "// @node a\n// @param size float length 1\n#define TWICE(x) \\\n   (2.0 * x)\nconst float edge = 1.0;\n"
      "float sdf(vec3 p) { vec2 q = p.xy; float other = edge; return length(q) - TWICE(size) - other; }\n",
      NodeKind::Primitive,
      "test",
      error
   );
   CHECK(type.has_value());
   const auto renamed = nodefile::copyOf(*type, "b").code;
   CHECK(renamed.find("#define b_TWICE(x)") != std::string::npos);
   CHECK(renamed.find("const float b_edge") != std::string::npos);
   CHECK(renamed.find("float other = b_edge; return length(q) - b_TWICE(size) - other;") != std::string::npos);
}

TEST_CASE(problemsAreFoundBeforeSaving)
{
   const auto library = loadedLibrary();
   auto box = *library.find("box");
   box.parameters[0].label = "a \"b\"";
   CHECK(nodefile::problem(box).find("double quote") != std::string::npos);
   box = *library.find("box");
   box.parameters[0].default_value.x = -1.0f;
   CHECK(nodefile::problem(box).find("outside") != std::string::npos);
   box.parameters[0].min_value = 5.0f;
   box.parameters[0].max_value = 1.0f;
   CHECK(nodefile::problem(box).find("larger") != std::string::npos);
   box = *library.find("box");
   box.name = " ";
   CHECK(!nodefile::problem(box).empty());
}

TEST_CASE(savedNodesAreReadFromTheUserFolder)
{
   const auto folder = std::filesystem::temp_directory_path() / "isoform_test_node_file";
   std::filesystem::remove_all(folder);
   auto library = loadedLibrary();
   auto copy = nodefile::copyOf(*library.find("spur_gear"), nodefile::freeId("Spur Gear", library));
   copy.name = "Small Gear";
   std::string error;
   CHECK(!nodefile::isUserNode(copy));
   CHECK(nodefile::save(copy, folder, error));
   CHECK(nodefile::isUserNode(copy));

   // saving again goes into the same file, a new node never overwrites one
   copy.name = "Smaller Gear";
   CHECK(nodefile::save(copy, folder, error));
   auto other = copy;
   other.origin.clear();
   CHECK(!nodefile::save(other, folder, error));

   CHECK(library.loadFolder(folder).empty());
   const auto* loaded = library.find("spur_gear_2");
   CHECK((loaded != nullptr) && (loaded->name == "Smaller Gear"));
   CHECK(library.find("spur_gear")->name == "Spur Gear");

   // the copy and the original work in one scene
   if (loaded != nullptr)
   {
      Scene scene;
      scene.insert(scene.makeShape(*library.find("spur_gear"), *library.find("union")), 0, 0);
      scene.insert(scene.makeShape(*loaded, *library.find("union")), 0, 1);
      const auto code = generateSceneCode(scene, library, ParameterBinding::Live).code;
      const std::string helper = "\nfloat spur_gear_half_tooth(";
      const auto first = code.find(helper);
      CHECK((first != std::string::npos) && (code.find(helper, first + 1) == std::string::npos));
      CHECK(code.find("\nfloat spur_gear_2_spur_gear_half_tooth(") != std::string::npos);
   }
   std::filesystem::remove_all(folder);
}
