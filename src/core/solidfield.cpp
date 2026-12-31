#include "core/solidfield.h"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

SolidField SolidField::of(const DistanceGrid& grid)
{
   SolidField field;
   field._node = std::make_shared<const Node>(Node{Op::Part, Blend::Sharp, 0.f, &grid, {}, nullptr, nullptr});
   return field;
}

SolidField SolidField::of(std::function<float(glm::vec3)> distance, const DistanceGrid* counted)
{
   SolidField field;
   if (distance)
   {
      field._node = std::make_shared<const Node>(Node{Op::Exact, Blend::Sharp, 0.f, counted, std::move(distance), nullptr, nullptr});
   }
   return field;
}

SolidField SolidField::combined(Op op, const SolidField& other, Blend blend, float radius) const
{
   if (empty() || other.empty())
   {
      return empty() ? other : *this;
   }
   SolidField field;
   field._node = std::make_shared<const Node>(Node{op, blend, radius, nullptr, {}, _node, other._node});
   return field;
}

SolidField SolidField::united(const SolidField& other, Blend blend, float radius) const
{
   return combined(Op::Union, other, blend, radius);
}

SolidField SolidField::intersected(const SolidField& other, Blend blend, float radius) const
{
   return combined(Op::Intersection, other, blend, radius);
}

SolidField SolidField::without(const SolidField& other, Blend blend, float radius) const
{
   // The GLSL subtract variants are the intersect variants with b's distance negated.
   return intersected(other.complement(), blend, radius);
}

GridSample SolidField::blendedMin(const GridSample& a, const GridSample& b, Blend blend, float radius)
{
   if (blend == Blend::Smooth)
   {
      // union_smooth.glsl: the quadratic smooth minimum. Near the crease the surface sinks into a fillet; the
      // direction mixes both by the same weight the GLSL uses for colours, which is the formula's slope.
      const float k = std::max(radius, 1e-5f);
      const float h = std::max(k - std::abs(a.value - b.value), 0.f) / k;
      const float w = std::clamp(0.5f + 0.5f * (a.value - b.value) / k, 0.f, 1.f);
      return {std::min(a.value, b.value) - h * h * k * 0.25f, glm::mix(a.gradient, b.gradient, w)};
   }
   const auto& nearer = (a.value <= b.value) ? a : b;
   if (blend == Blend::Chamfer)
   {
      // union_chamfer.glsl: a flat bevel at 45 degrees to both surfaces cuts the crease.
      constexpr float diagonal = 0.70710678f;
      const float bevel = (a.value + b.value - radius) * diagonal;
      if (bevel < nearer.value)
      {
         return {bevel, (a.gradient + b.gradient) * diagonal};
      }
   }
   return nearer;
}

SolidField SolidField::complement() const
{
   if (empty())
   {
      return *this;
   }
   SolidField field;
   field._node = std::make_shared<const Node>(Node{Op::Complement, Blend::Sharp, 0.f, nullptr, {}, _node, nullptr});
   return field;
}

std::optional<GridSample> SolidField::evaluate(const Node& node, glm::vec3 p)
{
   switch (node.op)
   {
      case Op::Exact:
      {
         if (node.grid)
         {
            // Beyond its grid a part is far from the point; the grid's cheap estimate does there, and a field joined
            // from many exact parts (a shell with sixteen speaker holes) costs only the parts near the point.
            const auto& grid = *node.grid;
            const auto last = grid.origin + glm::vec3(grid.size - 1) * grid.cell_size;
            if (glm::any(glm::lessThan(p, grid.origin)) || glm::any(glm::greaterThan(p, last)))
            {
               return evaluate(Node{Op::Part, Blend::Sharp, 0.f, node.grid, {}, nullptr, nullptr}, p);
            }
         }
         const auto difference = [&](glm::vec3 axis)
         { return (node.distance(p + axis * gradient_step) - node.distance(p - axis * gradient_step)) / (2.f * gradient_step); };
         return GridSample{node.distance(p), {difference({1.f, 0.f, 0.f}), difference({0.f, 1.f, 0.f}), difference({0.f, 0.f, 1.f})}};
      }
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
         if (node.blend == Blend::Sharp)
         {
            const bool take_a = (node.op == Op::Union) ? (a->value <= b->value) : (a->value >= b->value);
            return take_a ? a : b;
         }
         if (node.op == Op::Union)
         {
            return blendedMin(*a, *b, node.blend, node.radius);
         }
         // The blended maximum is the blended minimum of both turned inside out, which is exactly how the GLSL
         // intersect variants relate to the union ones.
         const auto flipped = blendedMin({-a->value, -a->gradient}, {-b->value, -b->gradient}, node.blend, node.radius);
         return GridSample{-flipped.value, -flipped.gradient};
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
   if ((node.op == Op::Part) || (node.op == Op::Exact))
   {
      if (node.grid && (std::ranges::find(grids, node.grid) == grids.end()))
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
