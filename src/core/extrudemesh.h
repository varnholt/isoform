#pragma once
#include "core/retopology.h"
#include "core/scene.h"

/// \brief whether an Extrude modifier cuts its rims at 45 degrees, which the exact mesh builders do not draw. Files saved
/// before the bevel existed have no such value.
bool hasBevel(const NodeInstance& extrude);

std::expected<PolygonMesh, std::string> extrudeMesh(const SceneObject& object);

std::expected<PolygonMesh, std::string>
roundedPanel(glm::vec2 size, float radius, float bottom, float top, float bevel, bool coarse = false);

/// \brief a rectangular window cut into a panel from its top: its corners in the panel's plane, the height of its
/// floor and the rounding of its corners. A floor at the panel's bottom is a hole through the panel.
struct PanelWindow
{
   glm::vec2 min{};
   glm::vec2 max{};
   float floor = 0;
   float radius = 0;  //!< small roundings only: each corner keeps one vertex, on the middle of its arc
};

/// \brief a rounded panel with a window cut into it, as quads: a ring of quads round the window on top, the window's
/// walls and a quad grid on its floor, or a second ring on the bottom when the window goes through. The window has to
/// lie inside the panel's flat top. With `edge`, the straight sides are split into quads about that long, and a bevel
/// under a quarter of it is left out.
std::expected<PolygonMesh, std::string>
windowedPanel(glm::vec2 size, float radius, float bottom, float top, float bevel, const PanelWindow& window, float edge = 0);

PolygonMesh deckCross(bool coarse = false);
