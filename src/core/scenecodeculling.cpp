#include "core/scenecodebuilder.h"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace scenecode
{

namespace
{
// a skipped object's box is grown by this share of its diagonal plus a minimum, so measuring and rounding errors never
// let the box cut into the object
constexpr auto bounds_padding_fraction = 0.02f;
constexpr auto bounds_padding_mm = 0.01f;
constexpr auto widest_heap = 1.6f;  // an uneven heap reaches at most this much further than its width (see union_heap)

/// \brief returns the largest length parameter of a node, e.g. a blend radius or an offset.
float largestLength(const NodeType& type, const NodeInstance& instance)
{
   auto largest = 0.0f;
   for (auto i = 0u; i < type.parameters.size(); ++i)
   {
      if (type.parameters[i].unit != ParameterUnit::Length)
      {
         continue;
      }
      const auto value = glm::abs((i < instance.values.size()) ? instance.values[i] : type.parameters[i].default_value);
      largest = std::max({largest, value.x, value.y, value.z});
   }
   return largest;
}
}  // namespace

std::optional<std::pair<std::string, std::string>>
SceneCodeBuilder::skipExpressions(const SceneObject& child, const NodeType& operation, const CullContext& context)
{
   if ((_bounds == nullptr) || (_bounds->find(child.id) == _bounds->end()))
   {
      return std::nullopt;
   }
   const auto box = skipBox(child, operation, context);
   if (!box)
   {
      return std::nullopt;
   }
   const auto box_lo = vector3({(*box)[0], (*box)[1], (*box)[2]});
   const auto box_hi = vector3({(*box)[3], (*box)[4], (*box)[5]});
   const auto to_group_units = number((*box)[6]);
   const auto margin = number((*box)[7]);
   return std::make_pair("boxDistance(world_point, " + box_lo + ", " + box_hi + ") * " + to_group_units, margin);
}

std::optional<std::array<float, 8>>
SceneCodeBuilder::skipBox(const SceneObject& child, const NodeType& operation, const CullContext& context) const
{
   if ((_bounds == nullptr) || !context.allowed)
   {
      return std::nullopt;
   }
   const auto [lo, hi] = paddedBox(child.id).value_or(std::make_pair(glm::vec3(-large_literal), glm::vec3(large_literal)));
   const auto reach = largestLength(operation, child.operation) * (operation.has_surround ? widest_heap : 1.0f);
   return std::array<float, 8>{lo.x, lo.y, lo.z, hi.x, hi.y, hi.z, 1.0f / context.stretch, reach + context.pull};
}

std::optional<std::pair<glm::vec3, glm::vec3>> SceneCodeBuilder::paddedBox(int id) const
{
   const auto found = (_bounds != nullptr) ? _bounds->find(id) : ObjectBoundsMap::const_iterator{};
   if ((_bounds == nullptr) || (found == _bounds->end()))
   {
      return std::nullopt;
   }
   const auto padding = bounds_padding_fraction * glm::length(found->second.max - found->second.min) + bounds_padding_mm;
   return std::make_pair(found->second.min - glm::vec3(padding), found->second.max + glm::vec3(padding));
}

std::string SceneCodeBuilder::boxDistanceExpression(const glm::vec3& lo, const glm::vec3& hi, const CullContext& context)
{
   return "boxDistance(world_point, " + vector3(lo) + ", " + vector3(hi) + ") * " + number(1.0f / context.stretch);
}

std::optional<std::string> SceneCodeBuilder::boxFloor(
   const SceneObject& object,
   const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
   const CullContext& context
)
{
   const auto shrinks = std::ranges::any_of(modifiers, [](const auto& modifier) { return modifier.first->has_adjust; });
   // table code keeps its structure while boxes come and go, so it has the floor before any box is measured
   if (!shrinks || ((_bounds == nullptr) && !_tables) || !context.allowed)
   {
      return std::nullopt;
   }
   const auto box = paddedBox(object.id);
   if (!box && (_binding == ParameterBinding::Baked))
   {
      return std::nullopt;
   }
   // as with skipping, live code keeps its structure: without a box the floor is zero everywhere
   const auto [lo, hi] = box.value_or(std::make_pair(glm::vec3(-large_literal), glm::vec3(large_literal)));
   return boxDistanceExpression(lo, hi, context);
}

std::string SceneCodeBuilder::raiseToFloor(const std::string& field, const std::string& floor)
{
   return "   " + field + " = (" + field + " < 0.0) ? " + field + " : max(" + field + ", " + floor + ");\n";
}

CullContext SceneCodeBuilder::memberContext(
   const SceneObject& group,
   const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
   const CullContext& parent
) const
{
   const auto scale = glm::abs(group.transform.scale);
   const auto smallest = std::max(std::min({scale.x, scale.y, scale.z}), std::numeric_limits<float>::min());
   CullContext context;
   context.allowed = parent.allowed;
   context.stretch = parent.stretch * std::max({scale.x, scale.y, scale.z});
   context.pull = parent.pull / smallest;
   for (const auto& [type, instance] : modifiers)
   {
      context.allowed = context.allowed && !type->has_warp;
      if (type->has_adjust)
      {
         context.pull += largestLength(*type, *instance);
      }
   }
   return context;
}

}  // namespace scenecode
