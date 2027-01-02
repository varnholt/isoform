#ifndef TILESUBJECT_H
#define TILESUBJECT_H

#include <expected>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/iconpicture.h"
#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief what the picture on a tile of the Create and Parts panels shows.
struct TileSubject
{
   std::string id;  //!< names the picture: the node's id, or one of the names in namespace tilesubject
   Scene scene;
   int object_id = 0;  //!< the object that fills the picture
   NodeKind kind = NodeKind::Primitive;
   bool cutter = false;                     //!< a hole: shown in a block whose front corner is cut away
   bool from_above = false;                 //!< an icon scene: seen from above, as src/icons draws it
   bool upright = false;                    //!< stands as it was built, also when it is long
   std::map<int, iconpicture::Part> parts;  //!< by object id; the others have the style's colour
   std::string key;                         //!< changes when the picture would look different, see tilesubject::forNode
};

/// \brief makes the subjects of all tiles. The pictures of those that come with Isoform are built in
/// (resources/tiles, drawn by src/icons/maketiles.cpp); only the user's own shapes are drawn while Isoform runs.
namespace tilesubject
{
// the tiles of the Create panel that stand for no node
constexpr const char* group = "new_group";
constexpr const char* shadow_box = "new_shadowbox";
constexpr const char* sun = "light_sun";
constexpr const char* omni = "light_omni";
constexpr const char* spot = "light_spot";
constexpr const char* sky = "light_sky";

/// \brief a shape, profile, hole or pattern as the library has it. Its key covers the code and the values of every node
/// it is made of and the shader files they call, so it stays the same when other things in Isoform change.
TileSubject forNode(const NodeType& type, const NodeLibrary& library);

/// \brief a part the user made from objects of a scene, as it stands there. Names do not change its key.
TileSubject forPart(const std::string& id, SceneObject object, const NodeLibrary& library);

/// \brief every tile whose picture is built in.
/// \param icon_scenes resources/icons: shapes that have an icon there are shown by its scene
/// \return an error message when one of the scenes cannot be read
std::expected<std::vector<TileSubject>, std::string> shipped(const NodeLibrary& library, const std::filesystem::path& icon_scenes);

/// \brief where the built-in picture of a tile is in the source tree and among the embedded files.
std::string picturePath(std::string_view id);

/// \brief the keys of the built-in pictures by tile, in the source tree: tells which ones are out of date.
constexpr const char* keys_path = "resources/tiles/keys.json";
}  // namespace tilesubject

#endif  // TILESUBJECT_H
