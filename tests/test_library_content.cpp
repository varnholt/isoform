#include <map>
#include <regex>
#include <set>
#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/nodelibrary.h"

// Checks the content of the built-in node library as a whole: every file loads, every node is presentable in
// the create panel, and the files can share one shader without name clashes. The GLSL itself is compiled by
// tools/check_glsl.py (a scene that uses every node) and by gpu_check.

namespace
{
constexpr auto library_prefix = "library/";

/// returns the id from the "// @node <id>" line of a node file, or an empty string
std::string nodeId(std::string_view text)
{
   static const std::regex pattern(R"(//\s*@node\s+(\w+))");
   std::match_results<std::string_view::const_iterator> match;
   if (std::regex_search(text.begin(), text.end(), match, pattern))
   {
      return match[1].str();
   }
   return {};
}

std::vector<EmbeddedFile> libraryFiles()
{
   std::vector<EmbeddedFile> files;
   for (const auto& file : embeddedFiles())
   {
      if (file.path.starts_with(library_prefix))
      {
         files.push_back(file);
      }
   }
   return files;
}

bool isEntryFunction(const std::string& name)
{
   static const std::set<std::string> entries{
      "sdf",
      "lamp",
      "lampArea",
      "warp",
      "adjust",
      "carve",
      "cutShare",
      "combine",
      "weight",
      "sdf2d",
      "warp2d",
      "adjust2d",
      "lift",
      "profile",
      "material",
      "mask",
      "pattern"
   };
   return entries.contains(name);
}
}  // namespace

TEST_CASE(everyLibraryFileLoads)
{
   NodeLibrary library;
   const auto errors = library.loadEmbedded();
   for (const auto& error : errors)
   {
      std::printf("  %s\n", error.c_str());
   }
   CHECK(errors.empty());

   for (const auto& file : libraryFiles())
   {
      const auto id = nodeId(file.text);
      const auto loaded = !id.empty() && (library.find(id) != nullptr);
      if (!loaded)
      {
         std::printf("  not loaded: %.*s\n", static_cast<int>(file.path.size()), file.path.data());
      }
      CHECK(loaded);
   }
}

TEST_CASE(nodeIdsAreUnique)
{
   std::map<std::string, std::string_view> owners;
   for (const auto& file : libraryFiles())
   {
      const auto id = nodeId(file.text);
      const auto [it, inserted] = owners.emplace(id, file.path);
      if (!inserted)
      {
         std::printf("  id '%s' used twice\n", id.c_str());
      }
      CHECK(inserted);
   }
}

TEST_CASE(nodesArePresentable)
{
   NodeLibrary library;
   library.loadEmbedded();
   for (const auto& file : libraryFiles())
   {
      const auto* type = library.find(nodeId(file.text));
      if (type == nullptr)
      {
         continue;
      }
      if (type->kind != NodeKind::Operation)
      {
         CHECK(!type->category.empty());
      }
      CHECK(!type->name.empty());
      for (const auto& parameter : type->parameters)
      {
         CHECK(!parameter.label.empty());
         const auto clamped = clampToSpec(parameter, parameter.default_value);
         const auto in_range = (clamped == parameter.default_value);
         if (!in_range)
         {
            std::printf("  %s: default of '%s' is outside its range\n", type->id.c_str(), parameter.name.c_str());
         }
         CHECK(in_range);
      }
   }
}

TEST_CASE(parameterNamesAreNotGlslNames)
{
   // parameters become function arguments, so a builtin name would hide the builtin inside the node
   static const std::set<std::string> reserved{"length", "distance",  "step",    "mix",    "radians", "degrees", "sign",   "round",
                                               "smooth", "sample",    "input",   "output", "filter",  "active",  "common", "partition",
                                               "min",    "max",       "abs",     "floor",  "fract",   "mod",     "clamp",  "dot",
                                               "cross",  "normalize", "reflect", "sin",    "cos",     "tan",     "atan",   "pow",
                                               "exp",    "log",       "sqrt",    "p",      "d",       "a",       "b",      "q"};
   NodeLibrary library;
   library.loadEmbedded();
   for (const auto& file : libraryFiles())
   {
      const auto* type = library.find(nodeId(file.text));
      if (type == nullptr)
      {
         continue;
      }
      for (const auto& parameter : type->parameters)
      {
         const auto clashes = reserved.contains(parameter.name) || isEntryFunction(parameter.name);
         if (clashes)
         {
            std::printf("  %s: parameter '%s' clashes with a GLSL name\n", type->id.c_str(), parameter.name.c_str());
         }
         CHECK(!clashes);
      }
   }
}

TEST_CASE(helperFunctionsDoNotClash)
{
   // only entry functions are renamed per node; helpers of all used nodes end up in one shader
   static const std::regex definition(R"((^|\n)[ \t]*(float|int|bool|vec2|vec3|vec4|mat2|mat3|void)\s+(\w+)\s*\()");
   std::map<std::string, std::string_view> owners;
   for (const auto& file : libraryFiles())
   {
      const std::string text(file.text);
      for (auto it = std::sregex_iterator(text.begin(), text.end(), definition); it != std::sregex_iterator(); ++it)
      {
         const auto name = (*it)[3].str();
         if (isEntryFunction(name))
         {
            continue;
         }
         const auto [owner, inserted] = owners.emplace(name, file.path);
         const auto clashes = !inserted && (owner->second != file.path);
         if (clashes)
         {
            std::printf("  helper '%s' is defined in two files\n", name.c_str());
         }
         CHECK(!clashes);
      }
   }
}
