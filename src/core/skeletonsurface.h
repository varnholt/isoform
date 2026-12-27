#ifndef SKELETONSURFACE_H
#define SKELETONSURFACE_H

#include "core/skeleton.h"

#include <glm/vec3.hpp>
#include <vector>

/// \brief how a Skeleton shape's surface is built, as a crocheted toy is: part by part (SurfaceCoordinates in
/// shaders/surface.glsl).
///
/// A part is a chain of links. The root's part runs from the root ball through the child with the largest radius, and
/// on through the child that carries straight on at every branch; every other child starts a part of its own that
/// runs out to a tip. Such a part starts its magic ring at the tip, as a crocheted arm starts at the hand, and ends
/// at the ball it hangs from, which belongs to the part it hangs from: there the parts meet in a seam, as on a sewn
/// toy. The root's part starts at the root ball. A leaf ball inside its parent ball (a cheek) is a bulge of the parent's
/// part, not a part of its own. A branch whose first ball sits inside the ball it hangs from (a hip in the belly, a
/// shoulder in the chest) starts its part at that first ball; the link between the two continues the parent's part, so
/// a limb is sewn on where it comes out of the body.
namespace skeleton
{
/// \brief values of one link's record in a ball list written with surfaces, after its values_per_link link values.
constexpr int values_per_surface_link = 15;

/// \brief where one link (skeleton::links, same order) lies in its part. Near is the link's end towards the part's
/// start ring, far the other end; for a single ball both are that ball.
struct SurfaceLink
{
   int part = 0;
   float along_at_near = 0.0f;           //!< mm over the surface from the part's start ring to the near ball's middle
   float part_length = 0.0f;             //!< mm over the surface from the start ring to the end ring
   bool near_is_second = false;          //!< the part runs from the link's second ball (Link::b) to its first
   glm::vec3 axis{0.0f, 0.0f, 1.0f};     //!< from near to far as the balls stand; the part's direction for a single ball
   glm::vec3 seam{0.0f, 1.0f, 0.0f};     //!< across the axis: where around is 0; carried along the part, so rows do not twist
   bool mirrored = false;                //!< the part mirrors another across X = 0: around runs the other way, so both match
   int previous = -1;                    //!< the part's link before this one, or -1
   int next = -1;                        //!< the part's link after this one, or -1
   bool far_belongs_to_another = false;  //!< the far ball is where the part hangs from another part
   int host = -1;  //!< the link whose surface this one continues (a bulge, or a limb's first link inside the body), or its own
};

/// \brief returns the record of every link of skeleton::links(balls), in that order.
std::vector<SurfaceLink> surfaceLinks(const std::vector<SkeletonBall>& balls);

/// \brief the coordinates of a point near the surface, as the shader's coordinates() computes them.
struct SurfacePoint
{
   int part = -1;
   float along = 0.0f;
   float part_length = 0.0f;
   float around = 0.0f;
   float ring = 0.0f;
   float ring_growth = 0.0f;
};

/// \brief returns the coordinates at p, as library/primitives/skeleton.glsl computes them for a skeleton with the
/// given blend radius: where a part blends into another its rows widen with the fillet.
SurfacePoint surfaceCoordinates(const std::vector<SkeletonBall>& balls, const glm::vec3& p, float blend_radius = 0.0f);
}  // namespace skeleton

#endif  // SKELETONSURFACE_H
