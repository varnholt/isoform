#ifndef BUILDOVERLAY_H
#define BUILDOVERLAY_H

#include <glm/vec2.hpp>

#include "gpu/viewportrenderer.h"

namespace buildoverlay
{
/// \brief while the scene shader builds: dims the view and shows a small box with the time so far and a bar.
/// The bar fills toward an estimate when an earlier build of a similar size was timed, and sweeps otherwise.
/// On the first start (first_start), the box says that the shaders are being prepared for this graphics card, which
/// happens only once, so a long wait does not look like a hang.
void draw(const SceneBuildProgress& progress, bool first_start, const glm::vec2& origin, const glm::vec2& size);

/// \brief while an opened scene waits for its objects to be measured (only the grid shows until then): the same box,
/// with how many objects are measured and a bar that fills with them.
void drawMeasuring(int measured, int total, float seconds, bool first_start, const glm::vec2& origin, const glm::vec2& size);
}  // namespace buildoverlay

#endif  // BUILDOVERLAY_H
