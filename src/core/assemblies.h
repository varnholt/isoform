#ifndef ASSEMBLIES_H
#define ASSEMBLIES_H

#include <optional>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief a ready-made group of shapes that the editor creates in one step, such as the Steam Deck.
///
/// Its parts are library nodes marked @hidden: scenes still load them, but the Create panel and menu show only the
/// assembly. The group comes from an example scene that is compiled into the program.
struct Assembly
{
   std::string id;           //!< unique, also used for drag and drop
   std::string name;         //!< UI name, and the name of the group in its scene
   std::string category;     //!< Create panel section, like a node's @category
   std::string scene_path;   //!< embedded scene file that holds the group
   std::string description;  //!< tooltip text
};

namespace assemblies
{
/// \brief returns every assembly the program knows.
const std::vector<Assembly>& all();

/// \brief returns the assemblies of one category, in the order they are listed.
std::vector<const Assembly*> inCategory(const std::string& category);

/// \brief reads the assembly's group from its scene, ready to insert into another scene (it gets fresh ids there).
/// \return std::nullopt and an error message when the scene is missing or holds no such group
std::optional<SceneObject> load(const Assembly& assembly, const NodeLibrary& library, std::string& error);
}  // namespace assemblies

#endif  // ASSEMBLIES_H
