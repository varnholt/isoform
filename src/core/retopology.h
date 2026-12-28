#pragma once
#include <array>
#include <expected>
#include <string>
#include "core/mesh.h"

struct PolygonFace
{
   // The original diagonal always joins corners 0 and 2. Triangles repeat corner 2.
   std::array<uint32_t, 4> corners;
   bool quad() const
   {
      return corners[2] != corners[3];
   }
   int cornerCount() const
   {
      return quad() ? 4 : 3;
   }
   bool operator==(const PolygonFace&) const = default;
};

struct PolygonMesh
{
   std::vector<glm::vec3> positions;
   std::vector<PolygonFace> faces;
   Mesh triangulate() const;
   /// \brief the triangle count once drawn: one per triangle, two per quad.
   std::size_t runtimeTriangles() const;
   /// \brief drops positions no face uses and renumbers the corners, keeping the order of first use.
   void removeUnusedCorners();
};

enum class Pairing
{
   Geometric,
   FlowAligned  //!< pairs along the surface flow; Quad Remesh uses it when it falls back to reducing the surface
};

// Tangent-plane constraint for a visible edge. Penalize displacement
// across the local field direction, leaving length free to adjust.
struct FlowConstraint
{
   uint32_t neighbour;
   glm::vec3 across;
};
using FlowConstraints = std::vector<std::vector<FlowConstraint>>;

// Open boundaries are allowed. Reject invalid triangles and inconsistent edge incidence.
std::expected<PolygonMesh, std::string>
pairTriangles(const Mesh& mesh, Pairing method = Pairing::Geometric, float creaseDegrees = 40.f, FlowConstraints* constraints = nullptr);
