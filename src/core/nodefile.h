#ifndef NODEFILE_H
#define NODEFILE_H

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "core/nodelibrary.h"

/// \brief writes node files and makes the user's own copies of nodes, for the Creator panel.
namespace nodefile
{
/// \brief returns the file of a node: its header lines followed by its GLSL. parseNodeType reads the same node back.
std::string write(const NodeType& type);

/// \brief makes an id out of a name ("My Box 2" gives "my_box_2") that no node of the library has yet.
std::string freeId(std::string_view name, const NodeLibrary& library);

/// \brief returns a copy of a node under another id. Its helper functions, constants and macros get new names, because
/// the copy and the original may be used in the same scene, and one shader cannot define a name twice.
NodeType copyOf(const NodeType& type, const std::string& id);

/// \brief returns why a node cannot be written to a file, in words for the user; empty when it can.
std::string problem(const NodeType& type);

/// \brief reads a node back from its own file text, so what follows from its code (its entry functions) is up to date.
/// \return nothing, and fills error in words for the user, when the file would not load
std::optional<NodeType> reread(const NodeType& type, std::string& error);

/// \brief returns the names a node's GLSL defines outside of any function: helper functions, constants, structs, macros.
std::set<std::string> definedNames(const std::string& code);

/// \brief returns true for a node of the user's own folder, false for a built-in one.
bool isUserNode(const NodeType& type);

/// \brief writes a node into the folder of its kind below the user's nodes folder, and sets its origin to the file. A
/// node that came from a file there goes back into that file. The old file stays as it is when writing fails.
/// \return false and fills error when the node has a problem or the file cannot be written
bool save(NodeType& type, const std::filesystem::path& nodes_folder, std::string& error);
}  // namespace nodefile

#endif  // NODEFILE_H
