#ifndef SCATTER_H
#define SCATTER_H

#include <cstdint>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <random>
#include <vector>

#include "core/heightgrid.h"
#include "core/scene.h"

/// \brief Scatter: copies of some objects spread over another object's upper surface, such as stones on sand. Finding
/// the places needs the GPU (gpu/placement.h); this part holds the settings and puts the copies into the scene.
///
/// The copies are ordinary objects, so each one can still be moved, changed or deleted. They sit in small groups by
/// place ("Patch 1", ...): the renderer then skips a whole patch at once, and hundreds of copies stay fast.
namespace scatter
{
constexpr int max_copies = 500;
constexpr float density_side_mm = 100.0f;  //!< a density counts the copies on a square with this side
constexpr auto field_type = "scatter_field";

/// \brief the part of the ground copies go to.
enum class AreaShape
{
   WholeGround,
   Rectangle,
   Circle,
};

struct Area
{
   AreaShape shape = AreaShape::WholeGround;
   glm::vec2 center{0.0f};     //!< world millimetres
   glm::vec2 size{100.0f};     //!< width and depth; an ellipse where they differ
   float soft_edge_mm = 0.0f;  //!< over this distance from the border inwards the copies get fewer and fewer

   /// \brief the share of the copies that stay at a place: 0 outside, 1 further in than the soft edge.
   float share(const glm::vec2& at) const;
};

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
   Area area;
   float brightness_variation = 0.0f;   //!< each copy's colours get brighter or darker by up to this share
   float hue_variation_degrees = 0.0f;  //!< and move round the colour circle by up to this much
   float disorder = 0.85f;              //!< fields only: 0 puts the copies in rows, 1 anywhere
   int ground_points = 33;              //!< fields only: how many heights are measured along each side of the area
   float patches = 0.0f;                //!< 0 spreads the copies evenly, 1 keeps the ground bare between loose patches of them
   float patch_size = 100.0f;           //!< millimetres a patch measures across, about
   int seed = 1;                        //!< another seed gives another arrangement, the same seed the same one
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
/// \param from_middle the place, seen from the middle of the area
float patchShare(const glm::vec2& from_middle, const Settings& settings);

/// \brief the share of the copies that stay at a place in the world, by the area and the patches.
float share(const glm::vec2& at, const Settings& settings);

/// \brief patchShare() on average over the area.
float meanPatchShare(const Settings& settings);

/// \brief one copy to make.
struct Copy
{
   int source_id = 0;
   glm::mat4 world{1.0f};  //!< from the copy's own space to the world
   float brighter = 0.0f;  //!< share its colours get brighter by
   float hue_turn = 0.0f;  //!< how far its colours move round the colour circle, radians
};

/// \brief puts the copies into a new group at the end of the scene, joined with \p operation. Returns the group's id,
/// 0 when there is nothing to place.
int insertCopies(Scene& scene, const std::vector<Copy>& copies, const NodeType& operation, const NodeLibrary& library);

/// \brief the copies of a field (the Scatter Field modifier): made by formula, so thousands cost little more than a few,
/// but none of them can be moved on its own.
struct Field
{
   std::vector<Copy> originals;  //!< world: from the original's own space to the field's, standing on z = 0 at its middle
   glm::vec2 room{1.0f};         //!< radius and height every original fits into
   glm::vec3 position{0.0f};     //!< of the field in the world; the area's centre
   float density = 1.0f;         //!< copies per 100 x 100 mm
   HeightGrid ground;            //!< empty for a flat one
};

/// \brief puts a field into a new group at the end of the scene. Returns the group's id, 0 when it cannot be made.
int insertField(Scene& scene, const Field& field, const Settings& settings, const NodeType& operation, const NodeLibrary& library);
}  // namespace scatter

#endif  // SCATTER_H
