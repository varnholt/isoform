#pragma once
#include <span>
#include "core/retopology.h"

// Construct a planar strip between strictly convex nested boundary loops.
// Outer winding defines the front. Either inner winding is accepted.
// Indices refer to the caller's positions. No input geometry is modified.
std::expected<std::vector<PolygonFace>, std::string> planarQuadBand(
   std::span<const glm::vec3> positions,
   std::span<const uint32_t> outer,
   std::span<const uint32_t> inner,
   size_t triangleBudget
);

struct PlanarBandCandidate
{
   std::vector<size_t> triangles;
   std::vector<uint32_t> outer, inner;
   std::vector<PolygonFace> faces;
};

// Find complete planar annuli on a closed mesh without changing its topology.
// Triangle IDs refer to the input. Candidates still need surface validation.
std::vector<PlanarBandCandidate> findPlanarBands(const Mesh& mesh);
