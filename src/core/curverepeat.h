#ifndef CURVEREPEAT_H
#define CURVEREPEAT_H

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <string>
#include <vector>

#include "core/scene.h"

/// \brief Repeat along a curve, as ZBrush's Insert Multi Mesh curve: copies of a part placed one after another along
/// a stroke drawn on the surface, each standing on the surface and turned along the stroke.
///
/// The copies are ordinary objects in a new group, so each one can still be moved, changed or deleted.
namespace curverepeat
{
constexpr int max_copies = 64;  //!< every copy costs shader time; more than this is almost always a mistake

struct Settings
{
   float spacing = 10.0f;     //!< millimetres from one copy to the next, at full size
   float scale = 1.0f;        //!< the size of the first copy, as a share of the part
   float end_scale = 1.0f;    //!< the size of the last copy, as a share of the first (0.3: they shrink along the stroke)
   float lift = 0.0f;         //!< millimetres the copies stand off the surface, along its normal
   int smoothing = 2;         //!< passes that even out the jitter of a hand-drawn stroke
   bool follow_curve = true;  //!< turn each copy along the stroke and the surface; off keeps the part's own rotation
};

/// \brief where one copy goes.
struct Placement
{
   glm::vec3 position{0.0f};
   glm::mat3 axes{1.0f};  //!< columns: X along the stroke, Y across it, Z the surface normal
   float scale = 1.0f;
};

/// \brief the copies' places along the stroke (world points in order) with the surface normal at each stroke point
/// (empty: world up everywhere). Evenly spaced by arc length, the first at the stroke's start; at most max_copies, a
/// longer stroke gets them spread wider. Empty when the stroke has no length.
std::vector<Placement> placements(const std::vector<glm::vec3>& stroke, const std::vector<glm::vec3>& normals, const Settings& settings);

/// \brief puts a copy of the object source_id at every placement, keeping the part's own rotation and scale on top of
/// the placement's frame, into a new group at the end of the scene combined with \p operation. Returns the group's id;
/// 0 when the object is missing, is a light or there is nothing to place.
int repeat(Scene& scene, int source_id, const std::vector<Placement>& placements, const NodeType& operation);
}  // namespace curverepeat

#endif  // CURVEREPEAT_H
