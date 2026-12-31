#ifndef SCENECODELISTS_H
#define SCENECODELISTS_H

#include "core/outlinecurve.h"
#include "core/scenecodebuilder.h"

#include <glm/vec3.hpp>

#include <cstddef>
#include <vector>

namespace scenecode
{
/// \brief appends a point list as the shaders read it (SceneCodeBuilder::pointList) and returns where it starts.
std::size_t packPointList(std::vector<float>& target, const std::vector<glm::vec3>& points, bool live);

/// \brief the letter pieces of a node's text, laid out by its values: in lines, or round a circle for a node with a
/// ring_radius.
std::vector<outlinecurve::Piece> textPieces(const NodeType& type, const NodeInstance& instance);

/// \brief appends a text's letter pieces as live shaders read them (SceneCodeBuilder::textList) and returns where they start.
std::size_t packTextList(std::vector<float>& target, const std::vector<outlinecurve::Piece>& pieces);

/// \brief appends a ball list's links (SceneCodeBuilder::ballList) at rest and returns where it starts.
std::size_t packBallList(std::vector<float>& target, const std::vector<SkeletonBall>& balls, BallListLayout layout, bool live);

/// \brief appends a point list's grid of pieces (outlinecurve::pieceGrid): origin, cells per mm, columns and rows,
/// per cell where its piece indices start, how many (-1: every piece) and its anchor (x, y, 1 inside or -1 outside),
/// then the indices. Live mode keeps room for grid_cells squared cells and entry_capacity indices; a grid that does
/// not fit is left out, as in Baked mode, where exports stay small: then every evaluation reads every piece.
void pieceGrid(
   std::vector<float>& target,
   const outlinecurve::PieceGrid& grid,
   bool live,
   std::size_t entry_capacity,
   int max_cells = grid_cells
);

/// \brief how many values one link of a ball list takes in a layout.
std::size_t ballListStride(BallListLayout layout);
}  // namespace scenecode

#endif  // SCENECODELISTS_H
