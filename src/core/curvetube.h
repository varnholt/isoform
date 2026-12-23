#ifndef CURVETUBE_H
#define CURVETUBE_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/skeleton.h"

/// \brief CurveTube, as in ZBrush: a tube swept along a stroke drawn on the surface.
///
/// The tube is a Skeleton shape (core/skeleton.h) whose balls form one chain along the stroke, so its round profile
/// can taper from start to end, and the result stays editable and poseable ball by ball with Edit balls.
namespace curvetube
{
struct Settings
{
   float radius = 2.0f;     //!< millimetres, at the start of the stroke
   float end_scale = 1.0f;  //!< the radius at the end, as a share of the start radius (0.2: a pointed horn)
   float spacing = 1.0f;    //!< balls this many radii apart; less follows the stroke more closely
   int smoothing = 2;       //!< passes that even out the jitter of a hand-drawn stroke
};

/// \brief returns the balls of a tube along the stroke (world points in order): evenly spaced by arc length, smoothed,
/// tapered from radius to radius * end_scale, each hanging from the one before. At most max_skeleton_balls; a longer
/// stroke gets its balls spread wider. Empty when the stroke has no length.
std::vector<SkeletonBall> balls(const std::vector<glm::vec3>& stroke, const Settings& settings);
}  // namespace curvetube

#endif  // CURVETUBE_H
