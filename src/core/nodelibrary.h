#ifndef NODELIBRARY_H
#define NODELIBRARY_H

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/nodetype.h"

/// \brief all node types the program knows: the built-in library plus nodes the user drops into a folder.
///
/// This is the extension point for new primitives, modifiers and boolean blends: a node is a GLSL file,
/// no compiling needed. A later node with the same id replaces an earlier one, so users can override built-ins.
class NodeLibrary
{
public:
   /// \brief returns the folder nodes of a kind live in, e.g. "primitives".
   static std::string_view folderOf(NodeKind kind);

   /// \brief returns the kind of the nodes in a folder of this name, if it is one of them.
   static std::optional<NodeKind> kindOfFolder(std::string_view folder);

   /// \brief adds or replaces a node type.
   void add(NodeType type);

   /// \brief loads library/primitives, library/modifiers and library/operations from the embedded files.
   /// \return one message per file that failed to parse
   std::vector<std::string> loadEmbedded();

   /// \brief loads primitives/, modifiers/ and operations/ below a folder on disk; missing folders are fine.
   /// \return one message per file that failed to parse
   std::vector<std::string> loadFolder(const std::filesystem::path& folder);

   /// \brief returns the node type with this id, or nullptr.
   const NodeType* find(std::string_view id) const;

   /// \brief returns the node types of one kind, sorted by category then order then name (see NodeType::order).
   std::vector<const NodeType*> ofKind(NodeKind kind) const;

   /// \brief returns ofKind() without the hidden types: what menus and listings offer for new work.
   std::vector<const NodeType*> offered(NodeKind kind) const;

   /// \brief returns the operation for a boolean mode and blend style, or nullptr.
   const NodeType* findOperation(BooleanMode mode, std::string_view blend) const;

   /// \brief returns the blend styles available for a mode, sharp first.
   std::vector<const NodeType*> operationsFor(BooleanMode mode) const;

   /// \brief returns a number that changes whenever a node is added or replaced, so kept pictures know they are old.
   int revision() const;

private:
   std::vector<NodeType> _types;
   int _revision = 0;
};

#endif  // NODELIBRARY_H
