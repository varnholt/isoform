#ifndef PRINTCHECK_H
#define PRINTCHECK_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/marchingtetrahedra.h"
#include "core/mesh.h"

/// \brief checks a model for what 3D printers struggle with: overhangs (surfaces facing down more steeply than a
/// limit, away from the build plate) and walls thinner than a minimum. The viewport shows the same rules
/// (shaders/printcheck.glsl).
namespace printcheck
{
struct Limits
{
   float min_wall_mm = 0.8f;
   float overhang_degrees = 45.0f;  //!< from the vertical: a wall is 0, a ceiling 90
};

/// \brief one connected patch of the surface that fails a check.
struct Region
{
   float area_mm2 = 0.0f;
   glm::vec3 centre{0.0f};  //!< area-weighted
   glm::vec3 low{0.0f};
   glm::vec3 high{0.0f};
   float thinnest_mm = 0.0f;  //!< thin walls only: the smallest thickness measured in the patch
};

struct Report
{
   float surface_area_mm2 = 0.0f;
   float plate_z = 0.0f;  //!< the build plate: the model's lowest point
   float overhang_area_mm2 = 0.0f;
   float thin_area_mm2 = 0.0f;      //!< both sides of a thin wall count
   std::vector<Region> overhangs;   //!< largest first
   std::vector<Region> thin_walls;  //!< largest first
};

/// \brief returns true when a surface with outward unit normal n faces down more steeply than the limit.
bool isOverhang(const glm::vec3& n, float overhang_degrees);

/// \brief returns how far a ray from surface point p into the model (against outward normal n) runs inside the
/// distance grid before it leaves the model; limit when it is still inside after limit millimetres.
float wallThickness(const DistanceGrid& grid, const glm::vec3& p, const glm::vec3& n, float limit);

/// \brief checks every triangle of a mesh made from grid (dualcontouring or marching tetrahedra).
Report check(const Mesh& mesh, const DistanceGrid& grid, const Limits& limits);
}  // namespace printcheck

#endif  // PRINTCHECK_H
