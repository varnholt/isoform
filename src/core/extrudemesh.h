#pragma once
#include "core/retopology.h"
#include "core/scene.h"

std::expected<PolygonMesh, std::string> extrudeMesh(const SceneObject& object);

std::expected<PolygonMesh, std::string>
roundedPanel(glm::vec2 size, float radius, float bottom, float top, float bevel, bool coarse = false);

PolygonMesh deckCross(bool coarse = false);
