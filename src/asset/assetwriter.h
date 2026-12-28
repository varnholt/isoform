#ifndef ASSETWRITER_H
#define ASSETWRITER_H

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "asset/mapbake.h"
#include "asset/uvunwrap.h"

/// \brief one object of an export: its name in the file and its mesh. All objects of a file share its maps.
struct AssetObject
{
   std::string name;
   UvMesh mesh;
};

/// \brief an object's place in a mesh that was joined from several: its name and its number of input vertices.
struct JoinedObject
{
   std::string name;
   std::uint32_t vertex_count = 0;
};

/// \brief takes the unwrap of a joined mesh apart again. The objects' vertices follow each other in the joined mesh, in
/// the order of \p joined; every triangle goes to the object its source vertices came from. The charts stay where they
/// are in the texture.
std::vector<AssetObject> splitObjects(const UvMesh& mesh, std::span<const JoinedObject> joined);

/// \brief writes the objects and their maps as one binary glTF 2.0 file (.glb), one named node and mesh per object, with
/// embedded PNG textures and one PBR metallic-roughness material named \p name. Converts Isoform's millimetres with Z up to glTF's metres
/// with Y up.
bool writeGlb(
   const std::filesystem::path& path,
   std::span<const AssetObject> objects,
   const BakedMaps& maps,
   const std::string& name,
   std::string& error
);

/// \brief writes the meshes as named OBJ objects with an MTL file next to it and the maps as PNG files (<name>_color.png,
/// _normal.png, _orm.png, _curvature.png); the MTL uses map_Kd, norm/map_Bump and the PBR extension keys (map_Pr, map_Pm).
bool writeObjWithMaps(const std::filesystem::path& path, std::span<const AssetObject> objects, const BakedMaps& maps, std::string& error);

/// \brief writes the maps as PNG files next to \p path, named <stem>_color.png, <stem>_normal.png, <stem>_orm.png and
/// <stem>_curvature.png.
bool writeMapPngs(const std::filesystem::path& path, const BakedMaps& maps, std::string& error);

/// \brief writes the curvature map next to \p path as <stem>_curvature.png; glTF has no slot for it, so a .glb export
/// puts it beside the file.
bool writeCurvaturePng(const std::filesystem::path& path, const BakedMaps& maps, std::string& error);

#endif  // ASSETWRITER_H
