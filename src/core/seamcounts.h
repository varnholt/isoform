#pragma once
#include <vector>

#include "core/regionsurface.h"
#include "core/seamnetwork.h"

/// \brief picks one edge count for every seam, so that all regions around it can be filled well.
namespace seamproto
{
/// \brief whether a region is a tube between two closed seams.
bool isTube(const SeamNetwork& network, const Region& region);

/// \brief the quarter turns to the left at the start of each seam around a region, when all its corners are near right
/// angles and it can be a piece of a flat lattice. Otherwise the result is empty.
///
/// The angles are measured on the surface, so a bent sheet counts as flat.
std::vector<int> cornerTurns(const SeamNetwork& network, const Region& region, const RegionMesh& mesh);

/// \brief picks the count of every seam, close to the wanted edge length and even around every region.
///
/// A seam gets an odd count only between two regions with right angles, where the balance keeps both outlines even.
/// The two ends of a tube get the same count. Around a region with right angles, opposite sides get the same sum where
/// that is possible, so that a lattice fits into it. The turns are those of cornerTurns() for each region.
std::vector<int> chooseSeamCounts(
   const PartSurface& surface,
   const SeamNetwork& network,
   const std::vector<std::vector<int>>& turnsByRegion,
   float targetEdge
);
}  // namespace seamproto
