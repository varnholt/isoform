#ifndef FLATFILL_H
#define FLATFILL_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec2.hpp>
#include <optional>
#include <vector>

/// \brief the most points an outline to fill may have; the search takes the fourth power of it.
constexpr size_t most_fill_points = 160;

/// \brief a flat shape filled with quads.
struct FlatFill
{
   std::vector<glm::vec2> points;               //!< the points inside the outline, numbered after the outline's own
   std::vector<std::array<uint32_t, 4>> quads;  //!< counter-clockwise
};

/// \brief fills a drawn shape, bays and all, with quads only and as few as look regular. Every point of the outline
/// becomes a corner of the mesh and none are added on it, so a wall can join it. Every other point, starting with the
/// first, is where the shape may be split; corners belong there, and the points between them lie on plain stretches.
/// \param outline counter-clockwise, an even number of points
/// \return nothing if the outline crosses itself or has too few or too many points
std::optional<FlatFill> fillWithQuads(const std::vector<glm::vec2>& outline);

/// \brief returns true if the lines from a to b and from c to d cross or touch; two on the same straight do only where they
/// overlap.
bool linesCross(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d);

#endif  // FLATFILL_H
