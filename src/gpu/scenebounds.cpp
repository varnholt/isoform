#include "gpu/scenebounds.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <glm/common.hpp>
#include <glm/vector_relational.hpp>
#include <limits>
#include <unordered_map>
#include <vector>

#include "core/nodelibrary.h"
#include "gpu/gl.h"

namespace
{
// measurements under way at once; enough to keep the driver's compile threads and the GPU busy
constexpr std::size_t max_jobs = 16;
constexpr std::size_t max_jobs_when_waiting = 64;
// samples queued on the GPU per frame, over all measurements: about as many as one long dispatch (see CellSampler), so
// the frame they land in stays short. Waiting callers queue without a limit.
constexpr std::size_t samples_per_frame = std::size_t{1} << 21;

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
   combine(seed, node.points.size());
   for (const auto& point : node.points)
   {
      combineVector(seed, point);
   }
   combine(seed, std::hash<std::string>{}(node.text));
   combine(seed, node.balls.size());
   for (const auto& ball : node.balls)
   {
      combineVector(seed, ball.position);
      combineFloat(seed, ball.radius);
      combine(seed, static_cast<std::size_t>(ball.parent + 1));
      // the pose swings the children about the ball, e.g. the timeline bends an arm (#163)
      combineVector(seed, ball.rotation_degrees);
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
   combineFloat(seed, object.transform.turn_degrees + object.transform.tick_degrees);
   for (const auto& modifier : object.modifiers)
   {
      combine(seed, nodeHash(modifier, library));
   }
   return seed;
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

/// a visible object with the hash of everything its object code depends on
struct Visit
{
   int id = 0;
   std::size_t signature = 0;
   bool from_members = false;  //!< a group whose box is exactly the enclosure of its members' boxes
};

/// returns true when a modifier of the object changes distances, e.g. rounds or hollows it, so a group's box can no
/// longer be built from its members' boxes. Warps only move points: they act on every member alike, and the members'
/// boxes are measured with them.
bool adjustsDistances(const SceneObject& object, const NodeLibrary& library)
{
   return std::any_of(
      object.modifiers.begin(),
      object.modifiers.end(),
      [&](const NodeInstance& modifier)
      {
         const auto* type = library.find(modifier.type_id);
         return modifier.enabled && ((type == nullptr) || type->has_adjust);
      }
   );
}

/// returns true when a group only joins its members with sharp unions: its surface is then the union of theirs, and
/// its box exactly the enclosure of their boxes. Cuts and blends need measuring: a cut can leave a box far too big.
bool joinsBySharpUnions(const SceneObject& group, const NodeLibrary& library)
{
   auto base = true;
   for (const auto& child : group.children)
   {
      if (!child.visible || (child.kind == SceneObject::Kind::Light))
      {
         continue;
      }
      // the base's operation is never used
      if (!base)
      {
         const auto* operation = library.find(child.operation.type_id);
         if ((operation == nullptr) || (operation->mode != BooleanMode::Union) || (largestLength(library, child.operation) > 0.0f))
         {
            return false;
         }
      }
      base = false;
   }
   return true;
}

/// returns the hash of an object's subtree; context is the hash of its ancestors' placement and stacks, adjusted
/// whether one of them changes distances
std::size_t visit(const SceneObject& object, const NodeLibrary& library, std::size_t context, bool adjusted, std::vector<Visit>& visits)
{
   adjusted = adjusted || adjustsDistances(object, library);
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
   visits.push_back({object.id, 0, (object.kind == SceneObject::Kind::Group) && !adjusted && joinsBySharpUnions(object, library)});
   for (const auto& child : object.children)
   {
      // lights have no surface to measure, so they take no part in the box of the scene
      if (!child.visible || (child.kind == SceneObject::Kind::Light))
      {
         continue;
      }
      combine(subtree, nodeHash(child.operation, library));
      combine(subtree, visit(child, library, child_context, adjusted, visits));
   }

   auto signature = subtree;
   combine(signature, context);
   visits[first_visit].signature = signature;
   return subtree;
}

float millisecondsSince(std::chrono::steady_clock::time_point start)
{
   return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
}

Bounds overlap(const Bounds& a, const Bounds& b)
{
   return {glm::max(a.min, b.min), glm::min(a.max, b.max)};
}

Bounds enclosing(const Bounds& a, const Bounds& b)
{
   return {glm::min(a.min, b.min), glm::max(a.max, b.max)};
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
      if (!child.visible || (child.kind == SceneObject::Kind::Light))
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

void SceneBounds::enableBackgroundBuilds()
{
   if (!hasParallelShaderCompile())
   {
      _programs.enableWorker();
   }
}

void SceneBounds::keepBoxesIn(const std::filesystem::path& file)
{
   _kept_boxes.open(file);
}

void SceneBounds::update(const Scene& scene, const NodeLibrary& library, float time_budget_ms)
{
   advance(scene, library, time_budget_ms, false);
}

void SceneBounds::measureAll(const Scene& scene, const NodeLibrary& library)
{
   do
   {
      advance(scene, library, std::numeric_limits<float>::max(), true);
   } while (!_complete);
}

void SceneBounds::advance(const Scene& scene, const NodeLibrary& library, float time_budget_ms, bool wait)
{
   const auto start = std::chrono::steady_clock::now();
   std::vector<Visit> visits;
   visit(scene.root(), library, 0, false, visits);
   // The synthetic root alone has no geometry. Avoid compiling and sampling an empty field.
   if (visits.size() == 1)
   {
      clear();
      _complete = true;
      return;
   }

   // forget what is gone, hidden or changed at once, so a stale box never clips anything; a measurement of an older
   // state is dropped, so only the newest one gets a box
   std::unordered_map<int, std::size_t> current;
   for (const auto& [id, signature, from_members] : visits)
   {
      current[id] = signature;
      const auto known = _signatures.find(id);
      if ((known != _signatures.end()) && (known->second != signature))
      {
         _signatures.erase(known);
         _bounds.erase(id);
      }
   }
   std::erase_if(_signatures, [&](const auto& entry) { return current.count(entry.first) == 0; });
   std::erase_if(_bounds, [&](const auto& entry) { return current.count(entry.first) == 0; });
   for (auto job = _jobs.begin(); job != _jobs.end();)
   {
      const auto found = current.find(job->id);
      if ((found == current.end()) || (found->second != job->signature))
      {
         _spare_buffers.push_back(job->measurement.takeBuffers());
         job = _jobs.erase(job);
      }
      else
      {
         ++job;
      }
   }

   auto sample_budget = wait ? std::numeric_limits<std::size_t>::max() : samples_per_frame;
   stepJobs(wait, start, time_budget_ms, sample_budget);

   int handled = 0;  // objects looked at this call, so boxes taken from the file still respect the time budget
   // members before their groups: they build quickly, and their boxes stand in for a group's until it is measured
   // a caller that waits for every box has no frame to keep smooth, so more objects are measured side by side
   const auto job_limit = wait ? max_jobs_when_waiting : max_jobs;
   for (auto visit = visits.rbegin(); (visit != visits.rend()) && (_jobs.size() < job_limit); ++visit)
   {
      const auto [id, signature, from_members] = *visit;
      const auto busy = std::any_of(_jobs.begin(), _jobs.end(), [&](const Job& job) { return job.id == id; });
      if ((_signatures.count(id) != 0) || busy)
      {
         continue;
      }
      if (((!_jobs.empty()) || (handled > 0)) && (millisecondsSince(start) > time_budget_ms))
      {
         break;
      }
      ++handled;
      // a sculpt object without modifiers knows its box: no need to measure it on the GPU, also during a stroke
      if (const SceneObject* object = scene.find(id);
          (object != nullptr) && (object->kind == SceneObject::Kind::Volume) && object->volume &&
          std::none_of(object->modifiers.begin(), object->modifiers.end(), [](const NodeInstance& m) { return m.enabled; }))
      {
         const Bounds& inside = object->volume->inside;
         if (glm::all(glm::lessThanEqual(inside.min, inside.max)))
         {
            const glm::mat4 world = scene.worldMatrix(id);
            Bounds box{glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest())};
            for (int corner = 0; corner < 8; ++corner)
            {
               const glm::vec3 point{
                  (corner & 1) ? inside.max.x : inside.min.x,
                  (corner & 2) ? inside.max.y : inside.min.y,
                  (corner & 4) ? inside.max.z : inside.min.z
               };
               const glm::vec3 placed = glm::vec3(world * glm::vec4(point, 1.0f));
               box.min = glm::min(box.min, placed);
               box.max = glm::max(box.max, placed);
            }
            _bounds[id] = box;
         }
         _signatures[id] = signature;
         continue;
      }
      // a group joined by sharp unions needs no program of its own: once its members' boxes are known, its box is
      // their enclosure. A member without a box (nothing visible) leaves the group to be measured.
      if (const SceneObject* object = scene.find(id); from_members && (object != nullptr))
      {
         const auto waiting = std::any_of(
            object->children.begin(),
            object->children.end(),
            [&](const SceneObject& child)
            { return child.visible && (child.kind != SceneObject::Kind::Light) && (_signatures.count(child.id) == 0); }
         );
         if (waiting)
         {
            continue;
         }
         ObjectBoundsMap derived;
         if (const auto box = combinedBounds(*object, library, _bounds, MissingMember::Unknown, derived))
         {
            _bounds[id] = *box;
            _signatures[id] = signature;
            continue;
         }
      }
      GeneratedScene code = generateObjectCode(scene, library, id);
      const auto kept_key = MeasuredBoxCache::keyOf(code);
      if (const auto* kept = kept_key ? _kept_boxes.find(*kept_key) : nullptr)
      {
         if (kept->box)
         {
            _bounds[id] = *kept->box;
         }
         _signatures[id] = signature;
         continue;
      }
      _jobs.push_back({id, signature, kept_key, BoundsMeasurement(std::move(code), spareBuffers(), glm::vec3(scene.worldMatrix(id)[3]))});
      // starts the program build at once, so the driver works on it until the next frame
      _jobs.back().measurement.step(_programs, false, sample_budget);
   }

   // groups that could not be measured as a whole get boxes from their members, so far ones can still be skipped
   _all = _bounds;
   combinedBounds(scene.root(), library, _bounds, MissingMember::Unknown, _all);

   _scene_bounds.reset();
   _complete = (_signatures.size() == visits.size());
   // the root holds the whole scene and is no object of its own, so it is not counted
   _progress = {
      static_cast<int>(_signatures.size()) - (_signatures.contains(scene.root().id) ? 1 : 0), static_cast<int>(visits.size()) - 1
   };
   if (_complete)
   {
      ObjectBoundsMap unused;
      _scene_bounds = combinedBounds(scene.root(), library, _all, MissingMember::LeftOut, unused);
   }
}

void SceneBounds::stepJobs(bool wait, std::chrono::steady_clock::time_point start, float time_budget_ms, std::size_t& sample_budget)
{
   // a waiting pass first takes up whatever every job has ready without blocking, so their GPU and CPU work overlaps
   // instead of each job being waited for in turn
   if (wait)
   {
      stepJobs(false, start, time_budget_ms, sample_budget);
   }
   // each job once, in turn, so a slow one does not hold the others back; at least one per call, so a tiny budget
   // still makes progress
   for (auto count = _jobs.size(); count > 0; --count)
   {
      auto job = std::move(_jobs.front());
      _jobs.pop_front();
      if (!job.measurement.step(_programs, wait, sample_budget))
      {
         _jobs.push_back(std::move(job));
      }
      else
      {
         if (job.measurement.result())
         {
            _bounds[job.id] = *job.measurement.result();
         }
         // code that does not build is tried again next time: the driver or the library may have changed
         if (job.kept_key && job.measurement.error().empty())
         {
            _kept_boxes.store(*job.kept_key, {job.measurement.result()});
         }
         _signatures[job.id] = job.signature;
         _spare_buffers.push_back(job.measurement.takeBuffers());
      }
      if (millisecondsSince(start) > time_budget_ms)
      {
         break;
      }
   }
}

CellBuffers SceneBounds::spareBuffers()
{
   if (_spare_buffers.empty())
   {
      return CellBuffers();
   }
   auto buffers = std::move(_spare_buffers.back());
   _spare_buffers.pop_back();
   return buffers;
}

const ObjectBoundsMap& SceneBounds::objectBounds() const
{
   return _all;
}

ObjectBoundsMap SceneBounds::currentBounds(const Scene& scene, const NodeLibrary& library) const
{
   std::vector<Visit> visits;
   visit(scene.root(), library, 0, false, visits);
   ObjectBoundsMap result;
   for (const auto& [id, signature, from_members] : visits)
   {
      // a group's box made up from its members' boxes alone has no signature and is left out: the members' boxes
      // still let the far ones be skipped
      const auto known = _signatures.find(id);
      const auto box = _all.find(id);
      if ((known != _signatures.end()) && (known->second == signature) && (box != _all.end()))
      {
         result.insert(*box);
      }
   }
   return result;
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

SceneBounds::Progress SceneBounds::progress() const
{
   return _progress;
}

void SceneBounds::clear()
{
   for (auto& job : _jobs)
   {
      _spare_buffers.push_back(job.measurement.takeBuffers());
   }
   _jobs.clear();
   _complete = false;
   _bounds.clear();
   _all.clear();
   _signatures.clear();
   _scene_bounds.reset();
   _progress = {};
}
