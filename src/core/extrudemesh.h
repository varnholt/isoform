#pragma once
#include "core/retopology.h"
#include "core/scene.h"

std::expected<PolygonMesh, std::string> extrudeMesh(const SceneObject& object);
