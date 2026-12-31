#ifndef NODEEDIT_H
#define NODEEDIT_H

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief changes a node's parameters together with its code, and finds the lines compiler messages are about.
namespace nodeedit
{
/// \brief a kind of parameter the user can add, with sensible first values.
struct ParameterTemplate
{
   const char* label;
   ParameterSpec spec;  //!< without a name
};

const std::vector<ParameterTemplate>& parameterTemplates();

/// \brief returns the names of GLSL's own functions, sorted.
std::span<const std::string_view> glslFunctions();

/// \brief returns why a parameter cannot have this name, in words for the user; empty when it can.
/// \param renamed the index of the parameter that gets the name, or -1 for a new one. A new one may take a name the
/// code already uses, as it is often written there first.
std::string parameterNameProblem(const NodeType& type, std::string_view name, int renamed = -1);

/// \brief adds a parameter at the end. The name must be free, see parameterNameProblem.
void addParameter(NodeType& type, ParameterSpec spec, const std::string& name);

/// \brief gives a parameter another name, in the code too. The name must be free.
void renameParameter(NodeType& type, int index, const std::string& name);

/// \brief removes a parameter and what the drawing steps say about it; the code keeps using its name until the user
/// changes it.
void removeParameter(NodeType& type, int index);

/// \brief moves a parameter to another place in the list.
void moveParameter(NodeType& type, int index, int to);

/// \brief drops drawing steps that no longer work, such as one that lost its parameter or a ring without a radius before it.
void tidyCreation(NodeType& type);

/// \brief adds #line directives to a node's code, so the compiler names the lines of the node file's code (from 1)
/// whatever the generator puts around it or leaves out.
std::string withLineMarks(const std::string& code);

/// \brief one compiler message about a node's code.
struct CompileMessage
{
   int line = 0;  //!< from 1 in the node's code; 0 when the message is about something else
   std::string text;
};

/// \brief picks the errors about code marked by withLineMarks out of a compiler log, in the words of NVIDIA, AMD, Intel
/// and Mesa drivers. Without one, the log's first error comes back with line 0.
/// \param id the node's id, which the generator puts in front of the names in its code
std::vector<CompileMessage> compileMessages(const std::string& log, const std::string& id);

/// \brief returns true when an object of the scene uses the node.
bool isUsed(const Scene& scene, std::string_view type_id);

/// \brief brings a scene's values in line with a node whose parameters changed: values keep their parameter, new
/// parameters get their default.
void matchParameters(Scene& scene, const NodeType& before, const NodeType& after);
}  // namespace nodeedit

#endif  // NODEEDIT_H
