#ifndef SCATTER_H
#define SCATTER_H

#include <cstdint>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <random>
#include <vector>

#include "core/scene.h"

/// \brief Scatter: copies of some objects spread over another object's upper surface, such as stones on sand. Finding
/// the places needs the GPU (gpu/placement.h); this part holds the settings and puts the copies into the scene.
///
/// The copies are ordinary objects, so each one can still be moved, changed or deleted. They sit in small groups by
/// place ("Patch 1", ...): the renderer then skips a whole patch at once, and hundreds of copies stay fast.
namespace scatter
{
constexpr int max_copies = 500;

struct Settings
{
   int count = 30;         //!< how many copies to place
   float density = 0.0f;   //!< above 0: this many copies per 100 x 100 mm of ground instead of count
   float min_size = 0.7f;  //!< smallest and largest copy, as a share of the original
   float max_size = 1.3f;
   float turn_degrees = 360.0f;      //!< copies are turned about the vertical by up to this much
   float tilt_degrees = 0.0f;        //!< copies lean over by up to this much, in any direction
   bool follow_slope = true;         //!< copies lie with the slope of the ground; off keeps them upright
   float max_slope_degrees = 50.0f;  //!< ground steeper than this stays free
   float spacing = 0.0f;             //!< millimetres left free between two copies at least
   float sink = 0.0f;                //!< millimetres a full-size copy sinks into the ground; smaller copies sink less
   bool avoid_others = true;         //!< leave ground free that other objects stand on
   float patches = 0.0f;             //!< 0 spreads the copies evenly, 1 keeps the ground bare between loose patches of them
   float patch_size = 100.0f;        //!< millimetres a patch measures across, about
   int seed = 1;                     //!< another seed gives another arrangement, the same seed the same one
};

/// \brief brings every value into its valid range.
void clamp(Settings& settings);

/// \brief random numbers that are the same on every system for the same seed.
class Random
{
public:
   explicit Random(int seed);

   /// \brief the next number from low to high.
   float between(float low, float high);

private:
   std::mt19937 _numbers;
};

/// \brief the share of the copies that stay at a place, by the patches they lie in. The Scatter Field modifier
/// (library/modifiers/scatter_field.glsl) computes the same patches.
/// \param from_middle the place, seen from the middle of the ground
float patchShare(const glm::vec2& from_middle, const Settings& settings);

/// \brief one copy to make.
struct Copy
{
   int source_id = 0;
   glm::mat4 world{1.0f};  //!< from the copy's own space to the world
};

/// \brief puts the copies into a new group at the end of the scene, joined with \p operation. Returns the group's id,
/// 0 when there is nothing to place.
int insertCopies(Scene& scene, const std::vector<Copy>& copies, const NodeType& operation);
}  // namespace scatter

#endif  // SCATTER_H
