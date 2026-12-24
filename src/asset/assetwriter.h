#ifndef ASSETWRITER_H
#define ASSETWRITER_H

#include <filesystem>
#include <string>

#include "asset/mapbake.h"
#include "asset/uvunwrap.h"

/// \brief writes the mesh and its maps as one binary glTF 2.0 file (.glb) with embedded PNG textures and a PBR
/// metallic-roughness material. Converts Isoform's millimetres with Z up to glTF's metres with Y up.
bool writeGlb(const std::filesystem::path& path, const UvMesh& mesh, const BakedMaps& maps, const std::string& name, std::string& error);

/// \brief writes the mesh as OBJ with an MTL file next to it and the maps as PNG files (<name>_color.png,
/// _normal.png, _orm.png, _curvature.png); the MTL uses map_Kd, norm/map_Bump and the PBR extension keys (map_Pr, map_Pm).
bool writeObjWithMaps(
   const std::filesystem::path& path,
   const UvMesh& mesh,
   const BakedMaps& maps,
   const std::string& name,
   std::string& error
);

/// \brief writes the maps as PNG files next to \p path, named <stem>_color.png, <stem>_normal.png, <stem>_orm.png and
/// <stem>_curvature.png.
bool writeMapPngs(const std::filesystem::path& path, const BakedMaps& maps, std::string& error);

/// \brief writes the curvature map next to \p path as <stem>_curvature.png; glTF has no slot for it, so a .glb export
/// puts it beside the file.
bool writeCurvaturePng(const std::filesystem::path& path, const BakedMaps& maps, std::string& error);

#endif  // ASSETWRITER_H
