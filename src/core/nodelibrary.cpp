#include "core/nodelibrary.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <sstream>
#include <tuple>

#include "core/embeddedfiles.h"

namespace
{
constexpr std::string_view sharp_blend = "sharp";
constexpr std::string_view node_file_extension = ".glsl";

/// the sub folder each kind of node lives in, both in the embedded library and in user folders
struct KindFolder
{
   NodeKind kind;
   std::string_view folder;
};

constexpr std::array<KindFolder, 7> kind_folders{{
   {NodeKind::Primitive, "primitives"},
   {NodeKind::Modifier, "modifiers"},
   {NodeKind::Operation, "operations"},
   {NodeKind::Profile, "profiles"},
   {NodeKind::Material, "materials"},
   {NodeKind::Mask, "masks"},
   {NodeKind::Pattern, "patterns"},
}};

constexpr std::string_view embedded_library_root = "library/";

bool readTextFile(const std::filesystem::path& path, std::string& text)
{
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      return false;
   }
   std::ostringstream buffer;
   buffer << stream.rdbuf();
   text = buffer.str();
   return true;
}
}  // namespace

std::string_view NodeLibrary::folderOf(NodeKind kind)
{
   return std::ranges::find(kind_folders, kind, &KindFolder::kind)->folder;
}

std::optional<NodeKind> NodeLibrary::kindOfFolder(std::string_view folder)
{
   const auto found = std::ranges::find(kind_folders, folder, &KindFolder::folder);
   return (found == kind_folders.end()) ? std::nullopt : std::optional(found->kind);
}

void NodeLibrary::add(NodeType type)
{
   ++_revision;
   const auto existing = std::find_if(_types.begin(), _types.end(), [&](const auto& known) { return known.id == type.id; });
   if (existing != _types.end())
   {
      *existing = std::move(type);
      return;
   }
   _types.push_back(std::move(type));
}

std::vector<std::string> NodeLibrary::loadEmbedded()
{
   std::vector<std::string> errors;
   for (const auto& [kind, folder] : kind_folders)
   {
      const auto prefix = std::string(embedded_library_root) + std::string(folder) + "/";
      for (const auto& file : embeddedFiles())
      {
         if (!file.path.starts_with(prefix) || !file.path.ends_with(node_file_extension))
         {
            continue;
         }
         std::string error;
         auto type = parseNodeType(file.text, kind, file.path, error);
         if (!type)
         {
            errors.push_back(error);
            continue;
         }
         add(std::move(*type));
      }
   }
   return errors;
}

std::vector<std::string> NodeLibrary::loadFolder(const std::filesystem::path& folder)
{
   std::vector<std::string> errors;
   for (const auto& [kind, sub_folder] : kind_folders)
   {
      const auto directory = folder / sub_folder;
      std::error_code status;
      if (!std::filesystem::is_directory(directory, status))
      {
         continue;
      }

      // sorted, so which of two files with the same id wins does not depend on the file system
      std::vector<std::filesystem::path> paths;
      for (const auto& entry : std::filesystem::directory_iterator(directory, status))
      {
         if (entry.is_regular_file() && (entry.path().extension() == node_file_extension))
         {
            paths.push_back(entry.path());
         }
      }
      std::sort(paths.begin(), paths.end());

      for (const auto& path : paths)
      {
         const auto origin = path.generic_string();
         std::string text;
         if (!readTextFile(path, text))
         {
            errors.push_back(origin + ": cannot read the file");
            continue;
         }
         std::string error;
         auto type = parseNodeType(text, kind, origin, error);
         if (!type)
         {
            errors.push_back(error);
            continue;
         }
         add(std::move(*type));
      }
   }
   return errors;
}

int NodeLibrary::revision() const
{
   return _revision;
}

const NodeType* NodeLibrary::find(std::string_view id) const
{
   const auto found = std::find_if(_types.begin(), _types.end(), [&](const auto& type) { return type.id == id; });
   return (found == _types.end()) ? nullptr : &*found;
}

std::vector<const NodeType*> NodeLibrary::offered(NodeKind kind) const
{
   auto result = ofKind(kind);
   std::erase_if(result, [](const NodeType* type) { return type->hidden; });
   return result;
}

std::vector<const NodeType*> NodeLibrary::ofKind(NodeKind kind) const
{
   std::vector<const NodeType*> result;
   for (const auto& type : _types)
   {
      if (type.kind == kind)
      {
         result.push_back(&type);
      }
   }
   // a category sits where its first node does, so "Standard Primitives" can come before "Extended Primitives"
   std::map<std::string, int> category_order;
   for (const auto* type : result)
   {
      const auto [it, inserted] = category_order.try_emplace(type->category, type->order);
      it->second = std::min(it->second, type->order);
   }
   std::sort(
      result.begin(),
      result.end(),
      [&category_order](const auto* a, const auto* b)
      {
         return std::tuple(category_order.at(a->category), a->category, a->order, a->name) <
                std::tuple(category_order.at(b->category), b->category, b->order, b->name);
      }
   );
   return result;
}

const NodeType* NodeLibrary::findOperation(BooleanMode mode, std::string_view blend) const
{
   for (const auto& type : _types)
   {
      if ((type.kind == NodeKind::Operation) && (type.mode == mode) && (type.blend == blend))
      {
         return &type;
      }
   }
   return nullptr;
}

std::vector<const NodeType*> NodeLibrary::operationsFor(BooleanMode mode) const
{
   std::vector<const NodeType*> result;
   for (const auto& type : _types)
   {
      if ((type.kind == NodeKind::Operation) && (type.mode == mode))
      {
         result.push_back(&type);
      }
   }
   std::sort(
      result.begin(),
      result.end(),
      [](const auto* a, const auto* b)
      {
         const auto a_sharp = (a->blend == sharp_blend);
         const auto b_sharp = (b->blend == sharp_blend);
         if (a_sharp != b_sharp)
         {
            return a_sharp;
         }
         return a->name < b->name;
      }
   );
   return result;
}
