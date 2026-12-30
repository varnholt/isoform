#include "core/scenepieces.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <ranges>

namespace
{
constexpr float padding_share = 0.02f;  // measured boxes may be a little too small
constexpr float padding_mm = 0.01f;

BooleanMode modeOf(const SceneObject& object, const NodeLibrary& library)
{
   const NodeType* operation = library.find(object.operation.type_id);
   return (operation != nullptr) ? operation->mode : BooleanMode::Union;
}

bool isAddedSharply(const SceneObject& object, const NodeLibrary& library)
{
   const NodeType* operation = library.find(object.operation.type_id);
   return (operation == nullptr) || ((operation->mode == BooleanMode::Union) && (operation->blend == "sharp"));
}

/// \brief how far an object's operation changes the surface beside it: its largest length, such as a blend radius.
float operationReach(const SceneObject& object, const NodeLibrary& library)
{
   const NodeType* operation = library.find(object.operation.type_id);
   float reach = 0.0f;
   for (std::size_t i = 0; (operation != nullptr) && (i < operation->parameters.size()) && (i < object.operation.values.size()); ++i)
   {
      if (operation->parameters[i].unit == ParameterUnit::Length)
      {
         const glm::vec3 value = glm::abs(object.operation.values[i]);
         reach = std::max({reach, value.x, value.y, value.z});
      }
   }
   return reach;
}

/// \brief true for a group whose members lie in the scene as if they were not in a group.
bool isPlainGroup(const SceneObject& object)
{
   return (object.kind == SceneObject::Kind::Group) &&
          std::ranges::none_of(object.modifiers, [](const NodeInstance& modifier) { return modifier.enabled; });
}

const SceneObject* firstMember(const std::vector<SceneObject>& members)
{
   const auto first = std::ranges::find_if(members, hasVisibleGeometry);
   return (first != members.end()) ? &*first : nullptr;
}

/// \brief hides the cuts at the start of a group, which would become solid once what they cut is hidden. first is the
/// member the group starts with when nothing is hidden: that one is solid whatever its operation says.
void hideCutsOfNothing(std::vector<SceneObject>& members, int first, const NodeLibrary& library)
{
   for (auto& member : members)
   {
      if (!hasVisibleGeometry(member))
      {
         continue;
      }
      if ((member.id == first) || (modeOf(member, library) == BooleanMode::Union))
      {
         return;
      }
      member.visible = false;
   }
}

float largestScale(const Scene& scene, int id)
{
   const glm::mat4 world = scene.worldMatrix(id);
   return std::max({glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2]))});
}

bool reaches(const Bounds& bounds, const Bounds& box, float reach)
{
   const float padding = padding_share * glm::length(bounds.max - bounds.min) + padding_mm + reach;
   return glm::all(glm::lessThanEqual(bounds.min - padding, box.max)) && glm::all(glm::greaterThanEqual(bounds.max + padding, box.min));
}

void hideMembersOutside(const Scene& scene, SceneObject& group, const NodeLibrary& library, const ObjectBoundsMap& boxes, const Bounds& box)
{
   const SceneObject* start = firstMember(group.children);
   const int first = (start != nullptr) ? start->id : 0;
   float reach = 0.0f;
   for (const auto& member : group.children)
   {
      reach = std::max(reach, operationReach(member, library));
   }
   reach *= largestScale(scene, group.id);
   for (auto& member : group.children)
   {
      if (!hasVisibleGeometry(member) || ((member.id != first) && (modeOf(member, library) == BooleanMode::Intersect)))
      {
         continue;
      }
      if (const auto found = boxes.find(member.id); (found != boxes.end()) && !reaches(found->second, box, reach))
      {
         member.visible = false;
      }
      else if (isPlainGroup(member))
      {
         hideMembersOutside(scene, member, library, boxes, box);
      }
   }
   hideCutsOfNothing(group.children, first, library);
}

void collectAdditions(const SceneObject& group, const NodeLibrary& library, std::vector<int>& additions)
{
   const SceneObject* first = firstMember(group.children);
   for (const auto& member : group.children)
   {
      if (!hasVisibleGeometry(member) || ((&member != first) && !isAddedSharply(member, library)))
      {
         continue;
      }
      if (isPlainGroup(member))
      {
         collectAdditions(member, library, additions);
      }
      else
      {
         additions.push_back(member.id);
      }
   }
}

void keepMembers(SceneObject& group, const NodeLibrary& library, const std::vector<int>& additions)
{
   const SceneObject* start = firstMember(group.children);
   const int first = (start != nullptr) ? start->id : 0;
   for (auto& member : group.children)
   {
      if (!hasVisibleGeometry(member) || ((member.id != first) && !isAddedSharply(member, library)))
      {
         continue;
      }
      if (isPlainGroup(member))
      {
         keepMembers(member, library, additions);
      }
      else
      {
         member.visible = std::ranges::find(additions, member.id) != additions.end();
      }
   }
   hideCutsOfNothing(group.children, first, library);
}
}  // namespace

namespace scenepieces
{
void hideOutside(Scene& scene, const NodeLibrary& library, const ObjectBoundsMap& boxes, const Bounds& box)
{
   const Scene before = scene;
   hideMembersOutside(before, scene.root(), library, boxes, box);
}

std::vector<int> separateAdditions(const Scene& scene, const NodeLibrary& library)
{
   std::vector<int> additions;
   collectAdditions(scene.root(), library, additions);
   return additions;
}

void keepOnly(Scene& scene, const NodeLibrary& library, const std::vector<int>& additions)
{
   keepMembers(scene.root(), library, additions);
}
}  // namespace scenepieces
