#include "gpu/scenebounds.h"

#include <chrono>
#include <functional>
#include <unordered_set>
#include <vector>

namespace
{
// objects are first looked for within this far of the origin; a box that reaches the edge makes the search grow
constexpr float first_search_half_extent_mm = 1000.0f;
constexpr float search_growth = 4.0f;
constexpr int max_search_growths = 4;  // up to 256 m; whatever still reaches the edge (a half space) keeps no box
// a box closer to the search edge than this share of the search size may be cut off by it
constexpr float search_edge_fraction = 1.0f / 64.0f;

void combine(std::size_t& seed, std::size_t value)
{
   // the usual hash_combine mixing constant (the golden ratio as a 64-bit fraction)
   constexpr std::size_t mix = 0x9e3779b97f4a7c15ull;
   seed ^= value + mix + (seed << 6) + (seed >> 2);
}

void combineFloat(std::size_t& seed, float value)
{
   combine(seed, std::hash<float>{}(value));
}

void combineVector(std::size_t& seed, const glm::vec3& value)
{
   combineFloat(seed, value.x);
   combineFloat(seed, value.y);
   combineFloat(seed, value.z);
}

/// hashes what of a node changes the shape: its type (and that type's code), values and switch
std::size_t nodeHash(const NodeInstance& node, const NodeLibrary& library)
{
   std::size_t seed = std::hash<std::string>{}(node.type_id);
   combine(seed, node.enabled ? 1u : 0u);
   for (const auto& value : node.values)
   {
      combineVector(seed, value);
   }
   if (const auto* type = library.find(node.type_id))
   {
      combine(seed, std::hash<std::string>{}(type->code));
   }
   return seed;
}

std::size_t placementHash(const SceneObject& object, const NodeLibrary& library)
{
   std::size_t seed = 0;
   combineVector(seed, object.transform.position);
   combineVector(seed, object.transform.rotation_degrees);
   combineVector(seed, object.transform.scale);
   for (const auto& modifier : object.modifiers)
   {
      combine(seed, nodeHash(modifier, library));
   }
   return seed;
}

/// a visible object with the hash of everything its object code depends on
struct Visit
{
   int id = 0;
   std::size_t signature = 0;
};

/// returns the hash of an object's subtree; context is the hash of its ancestors' placement and stacks
std::size_t visit(const SceneObject& object, const NodeLibrary& library, std::size_t context, std::vector<Visit>& visits)
{
   const auto placement = placementHash(object, library);
   auto child_context = context;
   combine(child_context, placement);

   std::size_t subtree = static_cast<std::size_t>(object.kind);
   combine(subtree, placement);
   combine(subtree, nodeHash(object.shape, library));
   if (object.volume)
   {
      combine(subtree, object.volume->revision);
   }
   const auto first_visit = visits.size();
   visits.push_back({object.id, 0});
   for (const auto& child : object.children)
   {
      if (!child.visible)
      {
         continue;
      }
      combine(subtree, nodeHash(child.operation, library));
      combine(subtree, visit(child, library, child_context, visits));
   }

   auto signature = subtree;
   combine(signature, context);
   visits[first_visit].signature = signature;
   return subtree;
}

bool nearEdge(const Bounds& box, const Bounds& search)
{
   const auto edge = search_edge_fraction * (search.max.x - search.min.x);
   return glm::any(glm::lessThan(box.min, search.min + edge)) || glm::any(glm::greaterThan(box.max, search.max - edge));
}

/// measures one object; nothing when it is empty or larger than the largest search
std::optional<Bounds> measure(const GeneratedScene& code, VolumeSampler& sampler)
{
   auto half_extent = first_search_half_extent_mm;
   for (auto growth = 0; growth <= max_search_growths; ++growth, half_extent *= search_growth)
   {
      const Bounds search{glm::vec3(-half_extent), glm::vec3(half_extent)};
      std::string error;
      const auto box = sampler.findBounds(code, search, error);
      if (!box)
      {
         return std::nullopt;
      }
      if (!nearEdge(*box, search))
      {
         return box;
      }
   }
   return std::nullopt;
}
}  // namespace

void SceneBounds::update(const Scene& scene, const NodeLibrary& library, VolumeSampler& sampler, float time_budget_ms)
{
   std::vector<Visit> visits;
   visit(scene.root(), library, 0, visits);

   // forget what is gone, hidden or changed at once, so a stale box never clips anything
   std::unordered_set<int> visible;
   for (const auto& [id, signature] : visits)
   {
      visible.insert(id);
      const auto known = _signatures.find(id);
      if ((known != _signatures.end()) && (known->second != signature))
      {
         _signatures.erase(known);
         _bounds.erase(id);
      }
   }
   std::erase_if(_signatures, [&](const auto& entry) { return visible.count(entry.first) == 0; });
   std::erase_if(_bounds, [&](const auto& entry) { return visible.count(entry.first) == 0; });

   const auto start = std::chrono::steady_clock::now();
   auto measured_any = false;
   for (const auto& [id, signature] : visits)
   {
      if (_signatures.count(id) != 0)
      {
         continue;
      }
      // at least one object per call, so a tiny budget still makes progress
      const auto elapsed_ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
      if (measured_any && (elapsed_ms > time_budget_ms))
      {
         break;
      }
      measured_any = true;
      const auto code = generateObjectCode(scene, library, id);
      if (const auto box = measure(code, sampler))
      {
         _bounds[id] = *box;
      }
      _signatures[id] = signature;
   }

   _scene_bounds.reset();
   _complete = (_signatures.size() == visits.size());
   const auto root = _bounds.find(scene.root().id);
   if (_complete && (root != _bounds.end()))
   {
      _scene_bounds = root->second;
   }
}

const ObjectBoundsMap& SceneBounds::objectBounds() const
{
   return _bounds;
}

std::optional<Bounds> SceneBounds::boundsOf(int id) const
{
   const auto found = _bounds.find(id);
   if (found == _bounds.end())
   {
      return std::nullopt;
   }
   return found->second;
}

std::optional<Bounds> SceneBounds::sceneBounds() const
{
   return _scene_bounds;
}

bool SceneBounds::isComplete() const
{
   return _complete;
}

void SceneBounds::clear()
{
   _complete = false;
   _bounds.clear();
   _signatures.clear();
   _scene_bounds.reset();
}
