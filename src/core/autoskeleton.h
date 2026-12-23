#ifndef AUTOSKELETON_H
#define AUTOSKELETON_H

#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"
#include "core/skeleton.h"
#include "core/voxelvolume.h"

/// \brief Auto skeleton: fits the balls of a Skeleton shape (core/skeleton.h) to a sampled distance field, so any part
/// can become a ball tree that is easy to pose.
///
/// No learning, only geometry: the deepest points inside the shape lie on its medial axis (the middle line of every
/// limb), and the ball there that just touches the surface is the limb's thickness. The fit takes such balls deepest
/// first until the inside is covered, joins neighbours whose connecting line stays inside into a tree, roots it at the
/// largest ball, and drops the balls that a link between their neighbours already describes.
namespace autoskeleton
{
struct Settings
{
   int max_balls = max_skeleton_balls;
   float smallest_share = 0.08f;  //!< balls thinner than this share of the thickest one are left out
   float tolerance = 0.15f;       //!< a ball is dropped when its neighbours' link misses it by less than this share of its radius
};

struct Result
{
   std::vector<SkeletonBall> balls;  //!< parents before children, the root (the largest ball) first
   float blend = 0.0f;               //!< a blend radius that suits the ball sizes, millimetres
   float overlap = 0.0f;             //!< inside both the skeleton and the volume, divided by inside either (1: a perfect fit)
   int disconnected_parts = 0;       //!< pieces of the inside that had to be joined by a link through the outside
};

/// \brief fits a skeleton to the volume; the balls are in the volume's space. Empty balls when nothing is inside.
Result fit(const VoxelVolume& volume, const Settings& settings = {});

/// \brief returns how well the balls describe the volume: inside both divided by inside either, from samples on a
/// coarser grid of about max_samples points.
float overlap(const VoxelVolume& volume, const std::vector<SkeletonBall>& balls, float blend, int max_samples = 200000);

/// \brief puts a Skeleton shape with the fitted balls right after the source object, in its place: same group,
/// transform, operation, parent-space modifiers and material. The source stays in the scene, hidden, to compare with
/// or to go back to. The balls must be in the source's own space, as fit() returns them for its baked volume.
/// \return the new object's id, or 0 when the source is unknown, the result has no balls or the library has no
/// skeleton node
int insertSkeleton(Scene& scene, const NodeLibrary& library, int source_id, const Result& result);
}  // namespace autoskeleton

#endif  // AUTOSKELETON_H
