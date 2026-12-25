#include "gpu/rendercost.h"

#include <algorithm>
#include <map>

#include "gpu/glversion.h"

namespace
{
bool byTime(const PartCost& a, const PartCost& b)
{
   return a.time_share > b.time_share;
}

// notes for every object below `object` which top-level object it belongs to
void collectTopParts(const SceneObject& object, const SceneObject& top, std::map<int, const SceneObject*>& top_of)
{
   top_of[object.id] = &top;
   for (const auto& child : object.children)
   {
      collectTopParts(child, top, top_of);
   }
}
}  // namespace

namespace rendercost
{
std::string costViewCode(const std::string& code)
{
   // the cost per part is timed with the GPU's clock, which portable OpenGL does not have
   return std::string(glversion::isPortable() ? "" : "#extension GL_ARB_shader_clock : require\n") + "#define COST_VIEW\n" + code;
}

std::vector<PartCost> partCosts(const Scene& scene, const std::vector<PartComputations>& counts)
{
   auto calls = 0.0;
   auto ticks = 0.0;
   for (const auto& count : counts)
   {
      calls += count.calls;
      ticks += count.ticks;
   }
   std::vector<PartCost> parts;
   for (auto id = 0; id < static_cast<int>(counts.size()); ++id)
   {
      const auto& count = counts.at(static_cast<std::size_t>(id));
      if (count.calls == 0)
      {
         continue;
      }
      const auto* object = scene.find(id);
      parts.push_back(
         {id,
          (object != nullptr) ? object->name : std::string(),
          static_cast<float>(count.calls / calls),
          (ticks > 0.0) ? static_cast<float>(count.ticks / ticks) : 0.0f}
      );
   }
   std::sort(parts.begin(), parts.end(), byTime);
   return parts;
}

std::vector<PartCost> sumByTopPart(const Scene& scene, const std::vector<PartCost>& parts)
{
   std::map<int, const SceneObject*> top_of;
   for (const auto& top : scene.root().children)
   {
      collectTopParts(top, top, top_of);
   }
   std::map<int, PartCost> sums;
   for (const auto& part : parts)
   {
      const auto found = top_of.find(part.id);
      if (found == top_of.end())
      {
         continue;
      }
      auto& sum = sums[found->second->id];
      sum.id = found->second->id;
      sum.name = found->second->name;
      sum.share += part.share;
      sum.time_share += part.time_share;
   }
   std::vector<PartCost> tops;
   for (const auto& [id, sum] : sums)
   {
      tops.push_back(sum);
   }
   std::sort(tops.begin(), tops.end(), byTime);
   return tops;
}
}  // namespace rendercost
