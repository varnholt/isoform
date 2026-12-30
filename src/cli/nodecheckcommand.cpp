#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/filepaths.h"
#include "core/nodeedit.h"
#include "core/partobject.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "gpu/viewportrenderer.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>

namespace
{
/// \brief a scene of one shape that uses the node, so its code is compiled.
Scene sceneWith(const NodeType& node, const NodeLibrary& library)
{
   const auto& join = *library.find("union");
   Scene scene;
   if (node.kind == NodeKind::Pattern)
   {
      scene.insert(reliefSample(scene, node, library), 0, 0);
      return scene;
   }
   const bool flat = (node.kind == NodeKind::Profile) || node.isProfileModifier() || node.isLift();
   auto object = scene.makeShape((node.kind == NodeKind::Primitive) ? node : *library.find("box"), join);
   if (flat)
   {
      object = scene.makeShape((node.kind == NodeKind::Profile) ? node : *library.find("circle"), join);
   }
   if (node.kind == NodeKind::Modifier)
   {
      object.modifiers.push_back(NodeInstance::fromType(node));
   }
   if (flat && !node.isLift())
   {
      object.modifiers.push_back(NodeInstance::fromType(*library.find("extrude")));
   }
   MaterialLayer base;
   base.setLook((node.kind == NodeKind::Material) ? node : *library.find("basic"), library);
   object.material = {base};
   if (node.kind == NodeKind::Mask)
   {
      auto layer = base;
      layer.mask = NodeInstance::fromType(node);
      object.material.push_back(layer);
   }
   scene.insert(std::move(object), 0, 0);
   if (node.kind == NodeKind::Operation)
   {
      scene.insert(scene.makeShape(*library.find("sphere"), node), 0, 1);
   }
   return scene;
}

/// \brief returns what is wrong with the node file, empty when nothing is.
std::string nodeProblem(const std::string& file, NodeLibrary& library)
{
   const auto path = pathFromUtf8(file);
   const auto kind = NodeLibrary::kindOfFolder(pathToUtf8(std::filesystem::absolute(path).parent_path().filename()));
   if (!kind)
   {
      return file +
             ": put the file in a folder named after its kind: primitives, modifiers, operations, profiles, materials, masks or "
             "patterns";
   }
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      return file + ": cannot read the file";
   }
   const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
   std::string error;
   auto node = parseNodeType(text, *kind, file, error);
   if (!node)
   {
      return error;
   }
   // the compiler counts the lines of the code, the user those of the file
   const auto header_lines = static_cast<int>(std::count(text.begin(), text.end() - static_cast<std::ptrdiff_t>(node->code.size()), '\n'));
   node->code = nodeedit::withLineMarks(node->code);
   library.add(*node);
   const auto code = generateSceneCode(sceneWith(*node, library), library, ParameterBinding::Live);
   if (!code.errors.empty())
   {
      return file + ": " + code.errors.front();
   }
   OffscreenContext context;
   ViewportRenderer renderer;
   if (!context.create(error) || !renderer.initialize(error))
   {
      return "cannot check whether the GLSL compiles: " + error;
   }
   if (renderer.setScene(code))
   {
      return {};
   }
   std::string problems = file + ": the GLSL does not compile:";
   for (const auto& message : nodeedit::compileMessages(renderer.compileError(), node->id))
   {
      problems +=
         "\n" + ((message.line > 0) ? ("line " + std::to_string(message.line + header_lines) + ": ") : std::string()) + message.text;
   }
   return problems;
}
}  // namespace

int runValidateNode(const Arguments& arguments, NodeLibrary library)
{
   const auto problem = nodeProblem(arguments.scene, library);
   std::vector<std::string> problems;
   if (!problem.empty())
   {
      problems.push_back(problem);
   }
   if (arguments.json_output)
   {
      std::cout << json{{"ok", problems.empty()}, {"problems", problems}}.dump(1) << "\n";
   }
   else
   {
      printProblems(problems);
      std::cout << (problems.empty() ? "ok" : "the node has problems") << "\n";
   }
   return problems.empty() ? EXIT_SUCCESS : exit_problems;
}
