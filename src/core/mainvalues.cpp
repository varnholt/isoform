#include "core/mainvalues.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace
{
constexpr std::size_t shown_values = 4;
constexpr std::size_t shown_when_all = 5;  // one value is not worth leaving out

/// \brief adds the first values of a node; lists of points and balls are edited in the view.
/// \param skipped names of parameters that do not count
void addValues(
   std::vector<MainValues>& all,
   NodeInstance& node,
   const NodeLibrary& library,
   std::size_t most,
   std::initializer_list<std::string_view> skipped = {}
)
{
   const NodeType* type = library.find(node.type_id);
   if (type == nullptr)
   {
      return;
   }
   MainValues values{.node = &node, .type = type};
   const std::size_t known = std::min(type->parameters.size(), node.values.size());
   for (std::size_t i = 0; i < known; ++i)
   {
      const ParameterSpec& spec = type->parameters[i];
      const bool drawn = (spec.type == ParameterType::Points) || (spec.type == ParameterType::Balls);
      if (!drawn && (std::ranges::find(skipped, spec.name) == skipped.end()))
      {
         values.parameters.push_back(static_cast<int>(i));
      }
   }
   if (values.parameters.size() > most)
   {
      values.left_out = static_cast<int>(values.parameters.size() - most);
      values.parameters.resize(most);
   }
   if (!values.parameters.empty())
   {
      all.push_back(std::move(values));
   }
}

std::size_t shownOf(const NodeInstance& node)
{
   return (node.values.size() <= shown_when_all) ? shown_when_all : shown_values;
}
}  // namespace

std::vector<MainValues> mainValues(SceneObject& object, const NodeLibrary& library)
{
   std::vector<MainValues> all;
   if (object.kind != SceneObject::Kind::Shape)
   {
      return all;
   }
   if (!object.modifiers.empty() && !object.modifiers.back().pattern.empty())
   {
      NodeInstance& relief = object.modifiers.back();
      NodeInstance& pattern = relief.pattern.front();
      // how it is laid out was chosen to suit the shape
      addValues(all, pattern, library, shownOf(pattern), {"wrap", "radius"});
      addValues(all, relief, library, 1);
      return all;
   }
   addValues(all, object.shape, library, shownOf(object.shape));
   const auto lift = std::ranges::find_if(
      object.modifiers,
      [&](const NodeInstance& modifier)
      {
         const NodeType* type = library.find(modifier.type_id);
         return (type != nullptr) && type->isLift();
      }
   );
   if (lift != object.modifiers.end())
   {
      addValues(all, *lift, library, 1);
   }
   return all;
}
