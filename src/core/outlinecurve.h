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
