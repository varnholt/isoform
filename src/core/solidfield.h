#pragma once
#include <memory>
#include <optional>
#include <vector>
#include "core/gridsurface.h"
#include "core/marchingtetrahedra.h"

/// \brief the signed distance of a solid built from sampled parts: a part's own grid, or two solids united, one
/// taken from the other or both intersected, or everything outside a solid. Inside is negative.
class SolidField
{
public:
   SolidField() = default;
   /// \brief the part sampled in `grid`; the grid must outlive the field.
   static SolidField of(const DistanceGrid& grid);
   SolidField united(const SolidField& other) const;
   SolidField without(const SolidField& other) const;
   SolidField intersected(const SolidField& other) const;
   /// \brief everything outside this solid: the distance and its direction turned round.
   SolidField complement() const;

   /// \brief the distance at `p` and the direction away from the solid. Beyond a part's grid the distance grows by
   /// how far the point lies outside it, with the direction at the grid's edge. Nothing for an empty field.
   std::optional<GridSample> at(glm::vec3 p) const;
   /// \brief the grids of all parts, once each.
   std::vector<const DistanceGrid*> grids() const;
   bool empty() const
   {
      return !_node;
   }

private:
   enum class Op
   {
      Part,
      Union,
      Intersection,
      Complement
   };
   struct Node
   {
      Op op = Op::Part;
      const DistanceGrid* grid = nullptr;
      std::shared_ptr<const Node> a, b;
   };
   static std::optional<GridSample> evaluate(const Node& node, glm::vec3 p);
   static void collect(const Node& node, std::vector<const DistanceGrid*>& grids);
   SolidField combined(Op op, const SolidField& other) const;

   std::shared_ptr<const Node> _node;
};
