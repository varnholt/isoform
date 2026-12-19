#ifndef SCENEJSON_H
#define SCENEJSON_H

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>

#include "core/scene.h"

/// \brief turns a scene into JSON. Parameter values are stored by parameter name, so nodes can gain
/// parameters later without breaking old files.
nlohmann::json sceneToJson(
   const Scene& scene,
   const NodeLibrary& library,
   const std::filesystem::path& output_directory = {}
);

/// \brief reads a scene from JSON; unknown node types are kept as they are, missing parameters get defaults.
/// \return false and an error message when the JSON is not a scene
bool sceneFromJson(const nlohmann::json& json, const NodeLibrary& library, Scene& scene, std::string& error);

/// \brief writes a scene file (.isoform, JSON text).
bool saveScene(const std::filesystem::path& path, const Scene& scene, const NodeLibrary& library, std::string& error);

/// \brief reads a scene file.
bool loadScene(const std::filesystem::path& path, const NodeLibrary& library, Scene& scene, std::string& error);

#endif  // SCENEJSON_H
