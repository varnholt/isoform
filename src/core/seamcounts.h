#pragma once
#include <vector>

#include "core/regionsurface.h"
#include "core/seamnetwork.h"

/// \brief picks one edge count for every seam, so that all regions around it can be filled well.
namespace seamproto
{
/// \brief whether a region is a tube between two closed seams.
bool isTube(const SeamNetwork& network, const Region& region);

/// \brief for one outline, the quarter turns to the left at the start of each of its seams.
///
/// It is empty when a corner is not near a right angle, or when the outline does not go round exactly once.
using OutlineTurns = std::vector<int>;

/// \brief whether an outline with these turns goes around the outside of a flat lattice, and not around a hole in it.
bool isAroundLattice(const OutlineTurns& turns);

/// \brief the turns of each outline of a region. The angles are measured on the surface, so a bent sheet counts as flat.
std::vector<OutlineTurns> cornerTurns(const SeamNetwork& network, const Region& region, const RegionMesh& mesh);

/// \brief picks the count of every seam, close to the wanted edge length and even around every region.
///
/// A seam gets an odd count only between two outlines with right angles, where the balance keeps both outlines even.
/// The two ends of a tube get the same count. Around an outline with right angles, opposite sides get the same sum where
/// that is possible, so that a lattice fits into it. The turns are those of cornerTurns() for each region.
std::vector<int> chooseSeamCounts(
   const PartSurface& surface,
   const SeamNetwork& network,
   const std::vector<std::vector<OutlineTurns>>& turnsByRegion,
   float targetEdge
);
}  // namespace seamproto
