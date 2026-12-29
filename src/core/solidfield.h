#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "core/gridsurface.h"
#include "core/marchingtetrahedra.h"

/// \brief how the surfaces of two solids meet where they cross: in a sharp crease, rounded off by a quarter-pipe
/// fillet, or cut by a flat bevel. Matches library/operations/*_smooth.glsl and *_chamfer.glsl.
enum class Blend
{
   Sharp,
   Smooth,
   Chamfer
};

/// \brief the signed distance of a solid built from sampled parts: a part's own grid, or two solids united, one
/// taken from the other or both intersected, or everything outside a solid. Inside is negative.
class SolidField
{
public:
   SolidField() = default;
   /// \brief the part sampled in `grid`; the grid must outlive the field.
   static SolidField of(const DistanceGrid& grid);
   /// \brief a part given by its exact signed distance (such as CpuObjectSdf::distance), defined everywhere; the
   /// direction comes from central differences gradient_step apart. `counted`, when given, is the same part sampled
   /// on a grid (outliving the field): listed by grids() for counting volume, and read for points beyond the grid.
   static SolidField of(std::function<float(glm::vec3)> distance, const DistanceGrid* counted = nullptr);
   static constexpr float gradient_step = 1e-3f;  // mm
   /// \brief the two solids joined; with a blend the crease where they cross is rounded or bevelled `radius` wide.
   SolidField united(const SolidField& other, Blend blend = Blend::Sharp, float radius = 0.f) const;
   SolidField without(const SolidField& other, Blend blend = Blend::Sharp, float radius = 0.f) const;
   SolidField intersected(const SolidField& other, Blend blend = Blend::Sharp, float radius = 0.f) const;
   /// \brief everything outside this solid: the distance and its direction turned round.
   SolidField complement() const;

   /// \brief the distance at `p` and the direction away from the solid. Beyond a part's grid the distance grows by
   /// how far the point lies outside it, with the direction at the grid's edge. Nothing for an empty field.
   std::optional<GridSample> at(glm::vec3 p) const;
   /// \brief the grids of all parts, once each (an exact part's only when it was given one to count with).
   std::vector<const DistanceGrid*> grids() const;
   bool empty() const
   {
      return !_node;
   }

private:
   enum class Op
   {
      Part,
      Exact,
      Union,
      Intersection,
      Complement
   };
   struct Node
   {
      Op op = Op::Part;
      Blend blend = Blend::Sharp;
      float radius = 0.f;
      const DistanceGrid* grid = nullptr;
      std::function<float(glm::vec3)> distance;  // Op::Exact
      std::shared_ptr<const Node> a, b;
   };
   static std::optional<GridSample> evaluate(const Node& node, glm::vec3 p);
   static void collect(const Node& node, std::vector<const DistanceGrid*>& grids);
   SolidField combined(Op op, const SolidField& other, Blend blend, float radius) const;
   static GridSample blendedMin(const GridSample& a, const GridSample& b, Blend blend, float radius);

   std::shared_ptr<const Node> _node;
};
