#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "core/seamnetwork.h"

/// \brief one region of a part as a surface: the closest point on it, and a flat map of it.
namespace seamproto
{
using Triangle = std::array<uint32_t, 3>;

/// \brief finds the point of a set of triangles that is closest to a given one.
class TriangleTree
{
public:
   struct Hit
   {
      std::size_t triangle = 0;
      glm::vec3 weights{1.0f, 0.0f, 0.0f};  //!< of the triangle's corners
      glm::vec3 point{0.0f};
   };

   TriangleTree(std::vector<glm::vec3> positions, std::vector<Triangle> triangles);

   Hit closest(glm::vec3 p) const;

private:
   struct Node
   {
      glm::vec3 low;
      glm::vec3 high;
      std::size_t first = 0;  //!< the first triangle of a leaf, or the second child of an inner node
      std::size_t count = 0;  //!< the triangles of a leaf, zero for an inner node; its first child follows directly
   };

   std::size_t addNode(std::size_t first, std::size_t last);
   void searchNode(std::size_t node, glm::vec3 p, float& bestSquared, Hit& best) const;

   std::vector<glm::vec3> _positions;
   std::vector<Triangle> _triangles;
   std::vector<std::size_t> _order;  //!< the triangles in the order of the leaves
   std::vector<Node> _nodes;
};

/// \brief a region's own triangles, with the vertices renumbered.
struct RegionMesh
{
   std::vector<glm::vec3> positions;
   std::vector<Triangle> triangles;
   std::vector<std::vector<uint32_t>> outlines;  //!< the vertices around each outline, in the outline's direction
};

RegionMesh meshOfRegion(const PartSurface& surface, const SeamNetwork& network, const Region& region);

float areaOf(const RegionMesh& mesh);

/// \brief the turn at which each point of a loop lies when the loop is laid around a circle by its length, from 0 to 2 pi.
std::vector<float> turnsAlongLoop(const std::vector<glm::vec3>& loop);

/// \brief flattens a mesh, with the vertices of its first outline at the given places.
///
/// Every other vertex lies in a weighted middle of its neighbours. The weights keep angles where they can, but they are
/// never negative, so no triangle can fold when the outline is convex.
std::vector<glm::vec2> flatten(const RegionMesh& mesh, const std::vector<glm::vec2>& outlinePlaces);
}  // namespace seamproto
