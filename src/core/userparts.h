#ifndef USERPARTS_H
#define USERPARTS_H

#include <expected>
#include <filesystem>
#include <functional>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/bounds.h"
#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief a part the user made from objects of a scene. Placing it puts a copy into the scene, so scenes never need the
/// part again.
struct UserPart
{
   NodeType card;               //!< the part as searches and tiles see it: id, name and group; it is no node and has no code
   std::filesystem::path path;  //!< a scene file that holds the part as its only object
   SceneObject object;          //!< placed so that the point it is put down at is the origin
   int revision = 0;            //!< another number after every change of the object
};

/// \brief the user's own parts, one file each in a folder. Changes are on disk before they show here.
class UserParts
{
public:
   static constexpr const char* group = "My Parts";

   /// \brief reads every part in the folder. A missing folder is fine; the first part that is saved makes it.
   /// \return one message for each file that cannot be used; it is left out
   std::vector<std::string> load(const std::filesystem::path& folder, const NodeLibrary& library);

   /// \brief returns the parts in the order of their names.
   const std::vector<UserPart>& all() const;

   /// \brief returns the parts as partsearch::find takes them. Valid until the next change.
   std::vector<const NodeType*> cards() const;

   /// \brief returns the part with this id, or nullptr.
   const UserPart* find(std::string_view id) const;

   /// \brief returns why a part cannot get this name, in words for the user; empty when it can. Capitals make no difference.
   /// \param id the part that is renamed, empty for a new one
   std::string nameProblem(std::string_view name, std::string_view id = {}) const;

   /// \brief returns the name, or the name with the first number that makes it free.
   std::string freeName(const std::string& name) const;

   /// \brief saves a new part.
   /// \param object as userparts::fromScene makes it
   /// \return its id, or what went wrong
   std::expected<std::string, std::string> add(const std::string& name, SceneObject object, const NodeLibrary& library);

   /// \brief these change a part's file and return what went wrong, or an empty text.
   std::string rename(std::string_view id, const std::string& name, const NodeLibrary& library);
   std::string replace(std::string_view id, SceneObject object, const NodeLibrary& library);
   std::string remove(std::string_view id);

private:
   std::string write(const std::filesystem::path& path, SceneObject object, const NodeLibrary& library);

   std::filesystem::path _folder;
   std::vector<UserPart> _parts;
   int _last_revision = 0;
};

namespace userparts
{
/// \brief returns whether an id names a part of the user rather than a node.
bool isPartId(std::string_view id);

/// \brief returns the folder the editor and the command line tools keep the parts in.
std::filesystem::path defaultFolder();

/// \brief returns the point at which a part made of these objects is put down: the middle of the underside, or the origin
/// of a single shape, which its own modifiers and sizes refer to.
/// \param bounds_of measures an object in the world
glm::vec3 pivotOf(const Scene& scene, const std::vector<int>& ids, const std::function<std::optional<Bounds>(int)>& bounds_of);

/// \brief copies objects out of a scene: with modifiers, materials, paint and sculpts, without keys and without gears that
/// stay behind. Several objects become a group.
/// \param pivot the point of the scene that becomes the part's origin
/// \return the part, or why there is none, in words for the user
std::expected<SceneObject, std::string>
fromScene(const Scene& scene, const std::vector<int>& ids, const glm::vec3& pivot, const NodeLibrary& library);

/// \brief puts a copy of a part on top of everything in a scene.
/// \return the id of the copy
int place(Scene& scene, const UserPart& part, const glm::vec3& position);
}  // namespace userparts

#endif  // USERPARTS_H
