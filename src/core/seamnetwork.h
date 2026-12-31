#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <glm/vec3.hpp>

/// \brief finds the seams of a part-coloured surface, and places one set of points on each of them.
namespace seamproto
{
/// \brief a closed triangle surface with a part number for every triangle.
struct PartSurface
{
   std::vector<glm::vec3> positions;
   std::vector<std::array<uint32_t, 3>> triangles;  //!< all counter-clockwise seen from outside
   std::vector<int> triangleParts;
};

/// \brief a line along which two regions meet, from one corner to the next. A seam without a corner is a closed loop.
struct Seam
{
   std::vector<uint32_t> vertices;  //!< from start to end; a closed seam does not repeat its first vertex
   bool isClosed = false;
};

/// \brief one seam in the outline of a region.
struct SeamUse
{
   std::size_t seam = 0;
   bool isReversed = false;  //!< the outline walks the seam from its end to its start
};

/// \brief a connected piece of one part without a sharp edge that divides it.
struct Region
{
   int part = 0;
   std::vector<std::size_t> triangles;
   std::vector<std::vector<SeamUse>> outlines;  //!< each walked with the region on its left, seen from outside

   bool hasNoHandle = false;  //!< it can be laid flat, and does not touch itself

   bool isDisc() const
   {
      return hasNoHandle && (outlines.size() == 1);
   }
};

struct SeamNetwork
{
   std::vector<Seam> seams;
   std::vector<Region> regions;
};

/// \brief finds the regions of a surface and the seams between them.
///
/// Seams run where two parts meet, and where two faces meet at more than the crease angle (in radians). A sharp edge that
/// ends inside a region divides nothing and is no seam. The result is empty when the surface is not closed, or when its
/// triangles do not all face the same way.
///
/// A seam has a corner where other seams meet it, and where its direction turns sharply over the given reach. Part borders
/// follow the triangles and may be jagged; a reach of several triangles looks past that.
///
/// A region below the smallest area joins the neighbour in the same part that it shares the longest border with. Such
/// regions come from noise in a sampled surface, not from its shape.
std::optional<SeamNetwork> findSeams(const PartSurface& surface, float creaseAngle, float cornerReach, float smallestArea = 0.0f);

float seamLength(const PartSurface& surface, const Seam& seam);

/// \brief the edge count for a seam: even, so that every outline has an even number of edges and can be filled with quads.
int evenSeamCount(const PartSurface& surface, const Seam& seam, float targetEdge);

/// \brief places points along a seam at equal distances. An open seam gets one point more than edges, a closed one does not.
std::vector<glm::vec3> pointsAlongSeam(const PartSurface& surface, const Seam& seam, int edgeCount);

/// \brief joins the points of the seams around an outline to one loop, in the outline's direction, each corner once.
///
/// The loop begins where the outline's first seam starts, or ends when that one is reversed.
std::vector<glm::vec3> pointsAlongOutline(
   const std::vector<Seam>& seams,
   const std::vector<SeamUse>& outline,
   const std::vector<std::vector<glm::vec3>>& seamPoints
);
}  // namespace seamproto
