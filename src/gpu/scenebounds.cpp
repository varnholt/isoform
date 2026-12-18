#include "gpu/scenebounds.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <unordered_set>
#include <vector>

#include "core/nodelibrary.h"

namespace
{
// objects are looked for in cubes around the origin of these half sizes, in this order, until the box found keeps clear
// of the cube's edge; whatever still reaches it (a half space) keeps no box. The first cube is large, so far-apart
// parts (array copies) are all found. The smaller ones come next for fields that a modifier like Twist shrinks far
// away: their cells are fine enough to see past that halo, where the large cube takes the halo for surface.
constexpr std::array<float, 7> search_half_extents_mm{1000.0f, 64.0f, 256.0f, 4000.0f, 16000.0f, 64000.0f, 256000.0f};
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
   for (const auto half_extent : search_half_extents_mm)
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

Bounds overlap(const Bounds& a, const Bounds& b)
{
   return {glm::max(a.min, b.min), glm::min(a.max, b.max)};
}

Bounds enclosing(const Bounds& a, const Bounds& b)
{
   return {glm::min(a.min, b.min), glm::max(a.max, b.max)};
}

/// \brief the largest length among a node's values, e.g. an operation's blend radius
float largestLength(const NodeLibrary& library, const NodeInstance& instance)
{
   const auto* type = library.find(instance.type_id);
   auto largest = 0.0f;
   for (auto i = 0u; (type != nullptr) && (i < type->parameters.size()) && (i < instance.values.size()); ++i)
   {
      if (type->parameters[i].unit == ParameterUnit::Length)
      {
         const auto value = glm::abs(instance.values[i]);
         largest = std::max({largest, value.x, value.y, value.z});
      }
   }
   return largest;
}

/// \brief how boxes are combined when a member has none
enum class MissingMember
{
   Unknown,  //!< an added member without a box leaves the whole group without one: safe for skipping far objects
   LeftOut,  //!< it is left out: good enough to frame a view
};

/// \brief fills in boxes for groups that could not be measured as a whole, from their members' boxes, and returns the
/// object's box. What a member cuts away never grows the box: a subtracted member leaves it as it is, an intersected
/// one shrinks it to the overlap. Blends may bulge past their members, so the box grows by the largest blend radius.
std::optional<Bounds> combinedBounds(
   const SceneObject& object,
   const NodeLibrary& library,
   const ObjectBoundsMap& measured,
   MissingMember missing,
   ObjectBoundsMap& combined
)
{
   if (const auto found = measured.find(object.id); found != measured.end())
   {
      return found->second;
   }
   if (object.kind != SceneObject::Kind::Group)
   {
      return std::nullopt;
   }
   std::optional<Bounds> box;
   auto blend = 0.0f;
   auto first = true;
   auto all_known = true;
   for (const auto& child : object.children)
   {
      if (!child.visible)
      {
         continue;
      }
      const auto* operation = library.find(child.operation.type_id);
      const auto mode = (first || (operation == nullptr)) ? BooleanMode::Union : operation->mode;
      if (!first)
      {
         blend = std::max(blend, largestLength(library, child.operation));
      }
      first = false;
      const auto child_box = combinedBounds(child, library, measured, missing, combined);
      if (!child_box)
      {
         all_known = all_known && (mode != BooleanMode::Union);
         continue;
      }
      if (mode == BooleanMode::Union)
      {
         box = box ? enclosing(*box, *child_box) : *child_box;
      }
      else if ((mode == BooleanMode::Intersect) && box)
      {
         box = overlap(*box, *child_box);
      }
   }
   if (!box || glm::any(glm::greaterThan(box->min, box->max)) || (!all_known && (missing == MissingMember::Unknown)))
   {
      return std::nullopt;
   }
   box->min -= glm::vec3(blend);
   box->max += glm::vec3(blend);
   combined[object.id] = *box;
   return box;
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

   // groups that could not be measured as a whole get boxes from their members, so far ones can still be skipped
   _all = _bounds;
   combinedBounds(scene.root(), library, _bounds, MissingMember::Unknown, _all);

   _scene_bounds.reset();
   _complete = (_signatures.size() == visits.size());
   if (_complete)
   {
      ObjectBoundsMap unused;
      _scene_bounds = combinedBounds(scene.root(), library, _all, MissingMember::LeftOut, unused);
   }
}

const ObjectBoundsMap& SceneBounds::objectBounds() const
{
   return _all;
}

std::optional<Bounds> SceneBounds::boundsOf(int id) const
{
   const auto found = _all.find(id);
   if (found == _all.end())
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
   _all.clear();
   _signatures.clear();
   _scene_bounds.reset();
}
