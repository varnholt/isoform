#ifndef HEATRAMP_H
#define HEATRAMP_H

#include <imgui.h>

/// \brief the colour ramp of the viewport's heat maps (heatColor() in shaders/viewport.glsl): blue at 0 over green
/// and yellow to red at 1, and a bar that shows it in a legend.
namespace heatramp
{
ImVec4 color(float x);

/// \brief draws the ramp as a bar across the window's content width, from x = left to x = right.
void drawBar(float left, float right);
}  // namespace heatramp

#endif  // HEATRAMP_H
