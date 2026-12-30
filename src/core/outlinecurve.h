#ifndef OUTLINECURVE_H
#define OUTLINECURVE_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <vector>

/// \brief the curve of an Outline profile (library/profiles/outline.glsl) on the CPU: the same line and arc pieces
/// the shader measures, so the editor can draw where the surface really is and the checks can compare.
namespace outlinecurve
{
/// \brief the rounding value that marks a smooth point: the outline passes through it without a corner. Any negative
/// rounding means smooth; scene files write -1.
constexpr float smooth = -1.0f;
// Stored as explicit handle indices in scene files so old negative rounding values remain smooth.
constexpr float handle = -2.0f;
constexpr int bezier_steps = 24;
std::vector<glm::vec3> flatten(const std::vector<glm::vec3>& points, std::vector<int>* edges = nullptr);

/// \brief returns true when the list has a Bezier handle, which flattening turns into bezier_steps points.
inline bool hasHandles(const std::vector<glm::vec3>& points)
{
   for (const auto& point : points)
   {
      if (point.z == handle)
      {
         return true;
      }
   }
   return false;
}

/// \brief returns true when a point (x, y, rounding) is smooth.
inline bool isSmooth(const glm::vec3& point)
{
   return point.z < 0.0f && point.z != handle;
}

/// \brief one piece of the outline: a line, or a circular arc when it bends, from start (leaving along the unit
/// tangent) to end. edge is the index of the point the piece follows, so edge i runs from point i towards i + 1.
struct Piece
{
   glm::vec2 start{0.0f};
   glm::vec2 tangent{1.0f, 0.0f};
   glm::vec2 end{0.0f};
   int edge = 0;
};

/// \brief returns the pieces of the closed outline through points (x, y, rounding), in order; empty below 3 points.
std::vector<Piece> pieces(const std::vector<glm::vec3>& points);

/// \brief returns points along a piece, start and end included, no further apart than max_turn radians of arc.
std::vector<glm::vec2> sample(const Piece& piece, float max_turn);

/// \brief returns a circle (centre x, y and radius) around a piece and its chord, so the shader can skip measuring a
/// piece that is farther away than one it has already measured.
glm::vec3 boundingCircle(const Piece& piece);

/// \brief one closed loop of a chain of pieces, with a circle around it.
struct Loop
{
   std::size_t first = 0;
   std::size_t count = 0;
   glm::vec3 bound{0.0f};
};

/// \brief splits pieces into their closed loops, such as the outlines and holes of letters.
std::vector<Loop> loops(const std::vector<Piece>& pieces);

/// \brief a grid over the outline that lists, per cell, the only pieces an evaluation there has to read: every piece
/// that can be nearest to a point of the cell, then every other piece that reaches into the cell. Each cell also keeps
/// an anchor point inside it, away from every chord, and whether that point is inside the polygon of chords: a point of
/// the cell is inside when the anchor is and the segment between them crosses an even number of chords (then flipped
/// in each arc's bulge, as everywhere). Only pieces reaching into the cell can cross that segment, so measuring the
/// listed pieces gives exactly the full result.
struct PieceGrid
{
   glm::vec2 origin{0.0f};
   float cell_size = 1.0f;
   int columns = 0;  // 0: no grid, evaluations read every piece
   int rows = 0;
   std::vector<int> first;           // per cell, row by row: where its pieces start in entries
   std::vector<int> count;           // -1: the cell reads every piece
   std::vector<glm::vec2> anchor;    // per cell: a point inside it, away from every chord
   std::vector<bool> anchor_inside;  // per cell: the anchor is inside the polygon of chords
   std::vector<int> entries;         // piece indices
};

/// \brief returns the grid of pieces with at most max_cells cells along its longer side; no grid for an empty outline.
PieceGrid pieceGrid(const std::vector<Piece>& pieces, int max_cells);

/// \brief inserts a point on the edge that starts at point index, nearest to position; a Bezier edge is split there
/// so the curve keeps its shape. Returns the new point's index, or -1 when the list is full.
int insertOnEdge(std::vector<glm::vec3>& points, int index, const glm::vec2& position);

/// \brief inserts a point halfway along the edge that starts at point index, splitting a Bezier edge in two equal
/// parts. Returns the new point's index, or -1 when the list is full.
int insertHalfway(std::vector<glm::vec3>& points, int index);

/// \brief returns the signed distance from x to the outline (negative inside), as the shader computes it.
float signedDistance(const std::vector<Piece>& pieces, const glm::vec2& x);
}  // namespace outlinecurve

#endif  // OUTLINECURVE_H
