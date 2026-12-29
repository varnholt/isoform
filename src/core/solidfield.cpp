#include "core/solidfield.h"
#include <algorithm>
#include <glm/glm.hpp>

SolidField SolidField::of(const DistanceGrid& grid)
{
   SolidField field;
   field._node = std::make_shared<const Node>(Node{Op::Part, &grid, nullptr, nullptr});
   return field;
}

SolidField SolidField::combined(Op op, const SolidField& other) const
{
   if (empty() || other.empty())
   {
      return empty() ? other : *this;
   }
   SolidField field;
   field._node = std::make_shared<const Node>(Node{op, nullptr, _node, other._node});
   return field;
}

SolidField SolidField::united(const SolidField& other) const
{
   return combined(Op::Union, other);
}

SolidField SolidField::intersected(const SolidField& other) const
{
   return combined(Op::Intersection, other);
}

SolidField SolidField::without(const SolidField& other) const
{
   return intersected(other.complement());
}

SolidField SolidField::complement() const
{
   if (empty())
   {
      return *this;
   }
   SolidField field;
   field._node = std::make_shared<const Node>(Node{Op::Complement, nullptr, _node, nullptr});
   return field;
}

std::optional<GridSample> SolidField::evaluate(const Node& node, glm::vec3 p)
{
   switch (node.op)
   {
   case Op::Part:
   {
      const auto& grid = *node.grid;
      const auto last = grid.origin + glm::vec3(grid.size - 1) * grid.cell_size * 0.9999f;
      const auto inside = glm::clamp(p, grid.origin, last);
      auto sample = sampleGrid(grid, inside);
      if (sample)
      {
         sample->value += glm::distance(p, inside);
      }
      return sample;
   }
   case Op::Complement:
   {
      auto sample = evaluate(*node.a, p);
      if (sample)
      {
         sample->value = -sample->value;
         sample->gradient = -sample->gradient;
      }
      return sample;
   }
   case Op::Union:
   case Op::Intersection:
   {
      const auto a = evaluate(*node.a, p), b = evaluate(*node.b, p);
      if (!a || !b)
      {
         return a ? a : b;
      }
      const bool take_a = (node.op == Op::Union) ? (a->value <= b->value) : (a->value >= b->value);
      return take_a ? a : b;
   }
   }
   return std::nullopt;
}

std::optional<GridSample> SolidField::at(glm::vec3 p) const
{
   return _node ? evaluate(*_node, p) : std::nullopt;
}

void SolidField::collect(const Node& node, std::vector<const DistanceGrid*>& grids)
{
   if (node.op == Op::Part)
   {
      if (std::ranges::find(grids, node.grid) == grids.end())
      {
         grids.push_back(node.grid);
      }
      return;
   }
   collect(*node.a, grids);
   if (node.b)
   {
      collect(*node.b, grids);
   }
}

std::vector<const DistanceGrid*> SolidField::grids() const
{
   std::vector<const DistanceGrid*> grids;
   if (_node)
   {
      collect(*_node, grids);
   }
   return grids;
}
