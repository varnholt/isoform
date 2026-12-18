#ifndef SCENECHECK_H
#define SCENECHECK_H

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "core/nodelibrary.h"

/// \brief looks for mistakes in scene JSON that loading forgives: unknown node types, a node of the wrong kind
/// (a material where a primitive belongs), parameter names the node does not have, missing or repeated object ids.
///
/// Meant for scene files written by hand or by tools; the editor's own files pass.
/// \return one readable message per mistake, empty when the scene is clean
std::vector<std::string> checkSceneJson(const nlohmann::json& scene, const NodeLibrary& library);

#endif  // SCENECHECK_H
