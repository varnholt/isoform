#include "gpu/placement.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>
#include <memory>
#include <optional>
#include <utility>

#include "core/scenepieces.h"
#include "core/shadergenerator.h"
#include "gpu/boundsmeasurement.h"
#include "gpu/groundprobe.h"
#include "gpu/raycaster.h"

namespace
{
using Heights = std::vector<std::optional<float>>;

constexpr int drop_columns = 96;  // vertical lines per side of the square an object is compared with the ground in
constexpr int drop_passes = 3;    // each pass looks closer around the first place that touches
constexpr int scatter_columns = 32;
constexpr int scatter_passes = 2;
constexpr int area_columns = 64;     // lines per side to measure how much ground there is
constexpr int max_warped_drops = 3;  // a group's bend or twist changes how far a member moves, so it drops again
constexpr float settled_mm = 0.01f;
constexpr int candidates_per_round = 256;
constexpr int max_rounds = 24;
constexpr float covered_share = 0.02f;       // touching something else this share of its size before the ground: covered
constexpr float least_ground_share = 0.75f;  // of the ground a copy covers has to be there: none hangs over an edge
constexpr float no_limit_mm = 1.0e9f;
const glm::vec3 up(0.0f, 0.0f, 1.0f);
constexpr float room_reserve = 1.02f;        // the originals' measured sizes are a little uncertain
constexpr float cover_tolerance_mm = 0.05f;  // something this much above the ground covers it
constexpr float ground_tolerance = 0.02f;    // a field may lie this share of a copy's height off the measured ground
constexpr float most_cells_per_copy = 2.7f;  // see fieldCells() in library/modifiers/scatter_field.glsl

/// an object to put down: its shape around the centre of its box
struct Body
{
   std::string name;
   GeneratedScene code;
   glm::vec3 center{0.0f};
   float radius = 0.0f;     //!< of the sphere around its box
   float footprint = 0.0f;  //!< how far it reaches sideways from the centre
   float top = 0.0f;
   float bottom = 0.0f;
};

/// where a body is held
struct Pose
{
   glm::vec3 position{0.0f};  //!< of the body's centre
   glm::mat3 axes{1.0f};
   float scale = 1.0f;
};

/// the square of vertical lines a body and the ground are compared along
struct Window
{
   glm::vec2 center{0.0f};
   float half = 0.0f;
   int columns = 0;

   float step() const
   {
      return 2.0f * half / static_cast<float>(columns);
   }

   glm::vec2 column(int index) const
   {
      const glm::vec2 place(static_cast<float>(index % columns), static_cast<float>(index / columns));
      return center - glm::vec2(half) + (place + 0.5f) * step();
   }
};

/// how far a body has to rise (negative: fall) to touch the ground, and where it touches
struct Contact
{
   float lift = 0.0f;
   glm::vec2 place{0.0f};
};

std::optional<Contact> firstContact(const Window& window, const Heights& ground, const Heights& bottom)
{
   std::optional<Contact> contact;
   for (std::size_t i = 0; i < ground.size(); ++i)
   {
      if (ground[i] && bottom[i] && (!contact || (*ground[i] - *bottom[i] > contact->lift)))
      {
         contact = Contact{*ground[i] - *bottom[i], window.column(static_cast<int>(i))};
      }
   }
   return contact;
}

/// measures heights along many vertical lines at once
class Surveyor
{
public:
   /// \brief the ground's highest point below start_z in every column of the windows; everywhere 0 without a probe.
   bool ground(GroundProbe* probe, const std::vector<Window>& windows, float start_z, std::vector<Heights>& heights, std::string& error)
   {
      std::vector<Ray> rays;
      for (const auto& window : windows)
      {
         for (int i = 0; i < window.columns * window.columns; ++i)
         {
            rays.push_back({glm::vec3(window.column(i), start_z), -up});
         }
      }
      Heights distances(rays.size(), start_z);
      if ((probe != nullptr) && !probe->cast(rays, distances, error))
      {
         return false;
      }
      collect(windows, distances, [&](std::size_t, float distance) { return start_z - distance; }, heights);
      return true;
   }

   /// \brief the lowest point of a body held in each pose, in every column of its window.
   bool bottoms(
      const Body& body,
      const std::vector<Pose>& poses,
      const std::vector<Window>& windows,
      std::vector<Heights>& heights,
      std::string& error
   )
   {
      std::vector<Ray> rays;
      const auto startOf = [&](std::size_t pose) { return poses[pose].position.z - 1.01f * body.radius * poses[pose].scale; };
      for (std::size_t pose = 0; pose < poses.size(); ++pose)
      {
         const auto& window = windows[pose];
         const glm::mat3 to_body = glm::transpose(poses[pose].axes);
         for (int i = 0; i < window.columns * window.columns; ++i)
         {
            const glm::vec3 start(window.column(i), startOf(pose));
            rays.push_back({body.center + to_body * (start - poses[pose].position) / poses[pose].scale, to_body * up});
         }
      }
      Heights distances;
      if (!_bodies.cast(body.code, rays, distances, error))
      {
         error = tooDetailedToMeasure(body.name);
         return false;
      }
      collect(windows, distances, [&](std::size_t pose, float distance) { return startOf(pose) + distance * poses[pose].scale; }, heights);
      return true;
   }

private:
   template <typename ToHeight>
   static void collect(const std::vector<Window>& windows, const Heights& distances, ToHeight to_height, std::vector<Heights>& heights)
   {
      heights.assign(windows.size(), {});
      std::size_t ray = 0;
      for (std::size_t w = 0; w < windows.size(); ++w)
      {
         for (int i = 0; i < windows[w].columns * windows[w].columns; ++i, ++ray)
         {
            heights[w].push_back(distances[ray] ? std::optional(to_height(w, *distances[ray])) : std::nullopt);
         }
      }
   }

   RayCaster _bodies;
};

std::optional<Bounds> measuredBox(const GeneratedScene& code, std::string& error)
{
   CellSamplerCache programs;
   BoundsMeasurement measurement(code, CellBuffers());
   while (!measurement.step(programs, true))
   {
   }
   error = measurement.error();
   return measurement.result();
}

bool makeBody(GeneratedScene code, const std::string& name, Body& body, std::string& error)
{
   const auto box = measuredBox(code, error);
   if (!box)
   {
      error = error.empty() ? ("\"" + name + "\" has no size that can be measured.") : tooDetailedToMeasure(name);
      return false;
   }
   body.name = name;
   body.code = std::move(code);
   body.center = 0.5f * (box->min + box->max);
   body.radius = 0.5f * glm::length(box->max - box->min);
   body.top = box->max.z;
   body.bottom = box->min.z;
   return true;
}

/// \brief moves the windows of bodies that touch closer around the place, for a finer look.
void lookCloser(Window& window, const Contact& contact)
{
   window.half = 2.0f * window.step();
   window.center = contact.place;
}

/// \brief how far one body has to move to touch the ground; nothing when no ground is below it.
bool restOn(Surveyor& surveyor, const Body& body, GroundProbe* ground, std::optional<Contact>& contact, std::string& error)
{
   Window window{glm::vec2(body.center), body.radius, drop_columns};
   const Pose pose{body.center};
   contact.reset();
   for (int pass = 0; pass < drop_passes; ++pass)
   {
      std::vector<Heights> heights;
      std::vector<Heights> bottoms;
      if (!surveyor.ground(ground, {window}, body.top, heights, error) || !surveyor.bottoms(body, {pose}, {window}, bottoms, error))
      {
         return false;
      }
      const auto found = firstContact(window, heights.front(), bottoms.front());
      if (!found)
      {
         return true;
      }
      if (!contact || (found->lift > contact->lift))
      {
         contact = found;
      }
      lookCloser(window, *contact);
   }
   return true;
}

void moveUp(Scene& scene, int id, float distance)
{
   const auto path = scene.pathTo(id);
   const glm::mat4 parent = (path.size() > 1) ? scene.worldMatrix(path[path.size() - 2]->id) : glm::mat4(1.0f);
   const glm::vec3 move = glm::inverse(glm::mat3(parent)) * (distance * up);
   scene.find(id)->transform.position += move;
   for (auto& track : scene.animation.tracks)
   {
      if ((track.object_id == id) && (track.target == "position"))
      {
         for (auto& key : track.keys)
         {
            key.value += move;
         }
      }
   }
}

void forgetBoxes(const SceneObject& object, ObjectBoundsMap& boxes)
{
   boxes.erase(object.id);
   for (const auto& child : object.children)
   {
      forgetBoxes(child, boxes);
   }
}

/// \brief drops the boxes that no longer hold once an object moves: its own, its members' and its groups'.
void forgetMovedBoxes(const Scene& scene, int id, ObjectBoundsMap& boxes)
{
   for (const auto* group : scene.pathTo(id))
   {
      boxes.erase(group->id);
   }
   forgetBoxes(*scene.find(id), boxes);
}

/// \brief a scene of nothing but one object, placed as it is in the world but with its pivot at the origin.
Scene alone(const Scene& scene, int id)
{
   Scene result;
   SceneObject object = *scene.find(id);
   glm::mat4 world = scene.worldMatrix(id);
   world[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
   object.transform = Transform::fromMatrix(world);
   object.visible = true;
   result.insert(std::move(object), 0, 0);
   return result;
}

/// \brief the slope of the ground below a window as its upward normal: the plane closest to the heights.
glm::vec3 groundNormal(const Window& window, const Heights& heights)
{
   double n = 0, sx = 0, sy = 0, sz = 0, sxx = 0, sxy = 0, syy = 0, sxz = 0, syz = 0;
   for (std::size_t i = 0; i < heights.size(); ++i)
   {
      if (!heights[i])
      {
         continue;
      }
      const glm::dvec2 at(window.column(static_cast<int>(i)) - window.center);
      const double z = *heights[i];
      n += 1;
      sx += at.x;
      sy += at.y;
      sz += z;
      sxx += at.x * at.x;
      sxy += at.x * at.y;
      syy += at.y * at.y;
      sxz += at.x * z;
      syz += at.y * z;
   }
   if (n < 3)
   {
      return up;
   }
   const double xx = sxx - sx * sx / n, xy = sxy - sx * sy / n, yy = syy - sy * sy / n;
   const double xz = sxz - sx * sz / n, yz = syz - sy * sz / n;
   const double determinant = xx * yy - xy * xy;
   if (std::abs(determinant) < 1e-12)
   {
      return up;
   }
   const auto slope_x = static_cast<float>((xz * yy - yz * xy) / determinant);
   const auto slope_y = static_cast<float>((yz * xx - xz * xy) / determinant);
   return glm::normalize(glm::vec3(-slope_x, -slope_y, 1.0f));
}

/// \brief the shortest turn that takes up to the given direction.
glm::mat3 leaningTo(const glm::vec3& direction)
{
   const glm::vec3 axis = glm::cross(up, direction);
   if (glm::length(axis) < 1e-6f)
   {
      return glm::mat3(1.0f);
   }
   const float angle = std::acos(std::clamp(glm::dot(up, direction), -1.0f, 1.0f));
   return glm::mat3(glm::rotate(glm::mat4(1.0f), angle, glm::normalize(axis)));
}

/// a place a copy may go to, with the random choices for it
struct Candidate
{
   std::size_t body = 0;
   Pose pose;
   glm::mat3 turn{1.0f};
   Window window;
   Heights target_heights;
};

/// finds the places of the copies, a round of candidates at a time
class Scatterer
{
public:
   Scatterer(const std::vector<Body>& bodies, const scatter::Settings& settings, const Bounds& target_box)
       : _bodies(bodies), _settings(settings), _random(settings.seed), _edge_random(settings.seed + 1)
   {
      for (const auto& body : bodies)
      {
         _start_z = std::max(_start_z, 2.0f * body.radius * settings.max_size);
      }
      _start_z += target_box.max.z;
   }

   /// \brief turns a density into a number of copies.
   bool countCopies(GroundProbe& target, int& count, std::string& error)
   {
      count = _settings.count;
      if (_settings.density <= 0.0f)
      {
         return true;
      }
      const glm::vec2 size = _settings.area.size;
      const Window window{_settings.area.center, 0.5f * std::max(size.x, size.y), area_columns};
      std::vector<Heights> heights;
      if (!_surveyor.ground(&target, {window}, _start_z, heights, error))
      {
         return false;
      }
      float hits = 0.0f;
      for (std::size_t i = 0; i < heights.front().size(); ++i)
      {
         hits += heights.front()[i] ? _settings.area.share(window.column(static_cast<int>(i))) : 0.0f;
      }
      const float area = hits * window.step() * window.step();
      const float wanted = _settings.density * area / (scatter::density_side_mm * scatter::density_side_mm);
      count = static_cast<int>(std::clamp(std::round(wanted), 1.0f, static_cast<float>(scatter::max_copies)));
      return true;
   }

   /// \brief tries one round of candidates and keeps the good ones, at most until there are count poses.
   bool round(GroundProbe& target, GroundProbe* others, std::size_t count, std::string& error)
   {
      std::vector<Candidate> candidates = guesses();
      if (!keepOnTarget(target, candidates, error))
      {
         return false;
      }
      std::vector<Window> windows;
      for (const auto& candidate : candidates)
      {
         windows.push_back(candidate.window);
      }
      std::vector<Heights> heights;
      if (!_surveyor.ground(&target, windows, _start_z, heights, error))
      {
         return false;
      }
      std::vector<Heights> covered(candidates.size());
      if ((others != nullptr) && !_surveyor.ground(others, windows, _start_z, covered, error))
      {
         return false;
      }
      const float steepest = std::cos(glm::radians(_settings.max_slope_degrees));
      std::vector<bool> usable(candidates.size());
      for (std::size_t i = 0; i < candidates.size(); ++i)
      {
         const glm::vec3 normal = groundNormal(windows[i], heights[i]);
         const auto grounded = std::ranges::count_if(heights[i], [](const auto& height) { return height.has_value(); });
         usable[i] = (normal.z >= steepest) && (static_cast<float>(grounded) >= least_ground_share * static_cast<float>(heights[i].size()));
         candidates[i].pose.axes = (_settings.follow_slope ? leaningTo(normal) : glm::mat3(1.0f)) * candidates[i].turn;
      }
      for (std::size_t body = 0; body < _bodies.size(); ++body)
      {
         if (!rest(target, body, candidates, heights, (others != nullptr) ? &covered : nullptr, usable, error))
         {
            return false;
         }
      }
      for (std::size_t i = 0; (i < candidates.size()) && (_placed.size() < count); ++i)
      {
         if (usable[i])
         {
            _placed.push_back(candidates[i]);
         }
      }
      return true;
   }

   const std::vector<Candidate>& placed() const
   {
      return _placed;
   }

private:
   std::vector<Candidate> guesses()
   {
      std::vector<Candidate> candidates;
      for (int i = 0; i < candidates_per_round; ++i)
      {
         Candidate candidate;
         // every candidate takes the same numbers in the same order, so a setting changes only what it is about
         const glm::vec2 low = _settings.area.center - 0.5f * _settings.area.size;
         const glm::vec2 high = _settings.area.center + 0.5f * _settings.area.size;
         const float x = _random.between(low.x, high.x);
         const float y = _random.between(low.y, high.y);
         const float choice = _random.between(0.0f, static_cast<float>(_bodies.size()));
         candidate.body = std::min(static_cast<std::size_t>(choice), _bodies.size() - 1);
         candidate.pose.scale = _random.between(_settings.min_size, _settings.max_size);
         const float turn = glm::radians(_random.between(0.0f, _settings.turn_degrees));
         const float tilt = glm::radians(_random.between(0.0f, _settings.tilt_degrees));
         const float tilt_towards = glm::radians(_random.between(0.0f, 360.0f));
         const glm::mat4 turned = glm::rotate(glm::mat4(1.0f), turn, up);
         candidate.turn =
            glm::mat3(glm::rotate(glm::mat4(1.0f), tilt, glm::vec3(std::cos(tilt_towards), std::sin(tilt_towards), 0.0f)) * turned);
         candidate.pose.position = glm::vec3(x, y, 0.0f);
         candidate.window = {glm::vec2(x, y), _bodies[candidate.body].radius * candidate.pose.scale, scatter_columns};
         const float share = scatter::share(glm::vec2(x, y), _settings);
         if ((share >= 1.0f) || (_edge_random.between(0.0f, 1.0f) < share))
         {
            candidates.push_back(std::move(candidate));
         }
      }
      return candidates;
   }

   float reach(const Candidate& candidate) const
   {
      return _bodies[candidate.body].footprint * candidate.pose.scale;
   }

   /// drops candidates beside the target and those too close to another copy
   bool keepOnTarget(GroundProbe& target, std::vector<Candidate>& candidates, std::string& error)
   {
      std::vector<Window> points;
      for (const auto& candidate : candidates)
      {
         points.push_back({candidate.window.center, 0.0f, 1});
      }
      std::vector<Heights> heights;
      if (!_surveyor.ground(&target, points, _start_z, heights, error))
      {
         return false;
      }
      std::vector<Candidate> kept;
      for (std::size_t i = 0; i < candidates.size(); ++i)
      {
         const auto close = [&](const Candidate& other) {
            return glm::distance(other.window.center, candidates[i].window.center) <
                   reach(other) + reach(candidates[i]) + _settings.spacing;
         };
         if (heights[i].front() && std::ranges::none_of(_placed, close) && std::ranges::none_of(kept, close))
         {
            candidates[i].pose.position.z = *heights[i].front();
            kept.push_back(std::move(candidates[i]));
         }
      }
      candidates = std::move(kept);
      return true;
   }

   /// lets the candidates that use one body down onto the target
   bool rest(
      GroundProbe& target,
      std::size_t body_index,
      std::vector<Candidate>& candidates,
      const std::vector<Heights>& target_heights,
      const std::vector<Heights>* covered,
      std::vector<bool>& usable,
      std::string& error
   )
   {
      const Body& body = _bodies[body_index];
      std::vector<std::size_t> chosen;
      std::vector<Pose> poses;
      std::vector<Window> windows;
      std::vector<Heights> heights;
      for (std::size_t i = 0; i < candidates.size(); ++i)
      {
         if (usable[i] && (candidates[i].body == body_index))
         {
            chosen.push_back(i);
            poses.push_back(candidates[i].pose);
            windows.push_back(candidates[i].window);
            heights.push_back(target_heights[i]);
         }
      }
      std::vector<std::optional<Contact>> contacts(chosen.size());
      for (int pass = 0; pass < scatter_passes; ++pass)
      {
         std::vector<Heights> bottoms;
         if (((pass > 0) && !_surveyor.ground(&target, windows, _start_z, heights, error)) ||
             !_surveyor.bottoms(body, poses, windows, bottoms, error))
         {
            return false;
         }
         for (std::size_t i = 0; i < chosen.size(); ++i)
         {
            const auto found = firstContact(windows[i], heights[i], bottoms[i]);
            if (!found)
            {
               continue;
            }
            if ((pass == 0) && (covered != nullptr))
            {
               const auto blocked = firstContact(windows[i], (*covered)[chosen[i]], bottoms[i]);
               usable[chosen[i]] = blocked && (blocked->lift - found->lift <= covered_share * body.radius * poses[i].scale);
            }
            contacts[i] = (contacts[i] && (contacts[i]->lift > found->lift)) ? contacts[i] : found;
            lookCloser(windows[i], *contacts[i]);
         }
      }
      for (std::size_t i = 0; i < chosen.size(); ++i)
      {
         usable[chosen[i]] = usable[chosen[i]] && contacts[i].has_value();
         candidates[chosen[i]].pose.position.z += (contacts[i] ? contacts[i]->lift : 0.0f) - _settings.sink * poses[i].scale;
      }
      return true;
   }

   const std::vector<Body>& _bodies;
   scatter::Settings _settings;
   scatter::Random _random;
   scatter::Random _edge_random;  //!< of its own, so soft edges and patches do not move the copies that stay
   float _start_z = 0.0f;
   Surveyor _surveyor;
   std::vector<Candidate> _placed;
};

/// \brief how far a body reaches sideways from its centre, measured on its outline from below.
bool measureFootprint(Body& body, std::string& error)
{
   Surveyor surveyor;
   const Window window{glm::vec2(body.center), body.radius, drop_columns};
   std::vector<Heights> bottoms;
   if (!surveyor.bottoms(body, {Pose{body.center}}, {window}, bottoms, error))
   {
      return false;
   }
   for (std::size_t i = 0; i < bottoms.front().size(); ++i)
   {
      if (bottoms.front()[i])
      {
         body.footprint = std::max(body.footprint, glm::distance(window.column(static_cast<int>(i)), window.center) + window.step());
      }
   }
   return true;
}
/// what copies are spread over
struct Ground
{
   GeneratedScene code;
   Bounds box;
   std::string name;
   const NodeType* operation = nullptr;  //!< joins the copies
};

/// \brief measures the sources and the target, and turns "the whole ground" into the rectangle round it.
bool prepare(
   const Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& source_ids,
   int target_id,
   scatter::Settings& settings,
   std::vector<Body>& bodies,
   Ground& ground,
   std::string& error
)
{
   const SceneObject* target = scene.find(target_id);
   if ((target == nullptr) || (target_id == 0) || !hasVisibleGeometry(*target))
   {
      error = "Choose a visible shape or group to scatter over.";
      return false;
   }
   for (const int id : source_ids)
   {
      const SceneObject* source = scene.find(id);
      const auto target_path = scene.pathTo(target_id);
      if ((source == nullptr) || (source->kind == SceneObject::Kind::Light) || std::ranges::count(target_path, source))
      {
         error = "Choose shapes or groups to scatter that are not part of the ground.";
         return false;
      }
      Body body;
      const Scene own = alone(scene, id);
      if (!makeBody(generateSceneCode(own, library, ParameterBinding::Live), source->name, body, error) || !measureFootprint(body, error))
      {
         return false;
      }
      bodies.push_back(std::move(body));
   }
   ground.operation = library.findOperation(BooleanMode::Union, "sharp");
   if (bodies.empty() || (ground.operation == nullptr))
   {
      error = "Choose the objects to scatter.";
      return false;
   }
   ground.code = generateObjectCode(scene, library, target_id);
   const auto target_box = measuredBox(ground.code, error);
   if (!target_box)
   {
      error = error.empty() ? ("\"" + target->name + "\" goes on forever or cannot be measured, so there is no area to scatter over.")
                            : tooDetailedToMeasure(target->name);
      return false;
   }
   ground.box = *target_box;
   ground.name = target->name;
   if (settings.area.shape == scatter::AreaShape::WholeGround)
   {
      settings.area.center = 0.5f * glm::vec2(target_box->min + target_box->max);
      settings.area.size = glm::max(glm::vec2(target_box->max - target_box->min), glm::vec2(1.0e-3f));
   }
   return true;
}

/// \brief gives every copy its change of colour. They have random numbers of their own, so the places stay the same.
void tintCopies(std::vector<scatter::Copy>& copies, const scatter::Settings& settings)
{
   scatter::Random random(settings.seed);
   for (auto& copy : copies)
   {
      copy.brighter = random.between(-settings.brightness_variation, settings.brightness_variation);
      copy.hue_turn = glm::radians(random.between(-settings.hue_variation_degrees, settings.hue_variation_degrees));
   }
}

/// \brief measures the ground of a field over its area; steep and covered ground counts as none. low_z is the world height
/// the grid counts from. free_share is how much of the area gets copies, soft edge included.
bool measureGround(
   const Ground& ground,
   GroundProbe* others,
   const scatter::Settings& settings,
   float start_z,
   HeightGrid& grid,
   float& low_z,
   float& free_share,
   std::string& error
)
{
   const int side = settings.ground_points;
   // a hair inside the area, where a ray along the ground's border still meets it
   const glm::vec2 size = settings.area.size * 0.9999f;
   grid.columns = grid.rows = side;
   grid.origin = -0.5f * size;
   grid.spacing = size / static_cast<float>(side - 1);
   std::vector<Window> points;
   for (int row = 0; row < side; ++row)
   {
      for (int column = 0; column < side; ++column)
      {
         points.push_back({settings.area.center + grid.origin + grid.spacing * glm::vec2(column, row), 0.0f, 1});
      }
   }
   Surveyor surveyor;
   std::vector<Heights> heights;
   std::vector<Heights> covered(points.size());
   GroundProbe probe(ground.code, ground.name);
   if (!surveyor.ground(&probe, points, start_z, heights, error) ||
       ((others != nullptr) && !surveyor.ground(others, points, start_z, covered, error)))
   {
      return false;
   }
   low_z = std::numeric_limits<float>::max();
   for (const auto& height : heights)
   {
      low_z = std::min(low_z, height.front().value_or(low_z));
   }
   const float steepest = std::tan(glm::radians(std::min(settings.max_slope_degrees, 89.9f)));
   const auto heightAt = [&](int column, int row)
   { return heights[static_cast<std::size_t>(std::clamp(row, 0, side - 1) * side + std::clamp(column, 0, side - 1))].front(); };
   free_share = 0.0f;
   for (int row = 0; row < side; ++row)
   {
      for (int column = 0; column < side; ++column)
      {
         const auto index = static_cast<std::size_t>(row * side + column);
         const auto height = heightAt(column, row);
         bool usable = height.has_value();
         if (usable)
         {
            const auto slope = [&](std::optional<float> before, std::optional<float> after, float spacing)
            { return 0.5f * (after.value_or(*height) - before.value_or(*height)) / spacing; };
            const glm::vec2 rise(
               slope(heightAt(column - 1, row), heightAt(column + 1, row), grid.spacing.x),
               slope(heightAt(column, row - 1), heightAt(column, row + 1), grid.spacing.y)
            );
            usable = (glm::length(rise) <= steepest) &&
                     (covered[index].empty() || !covered[index].front() || (*covered[index].front() <= *height + cover_tolerance_mm));
         }
         grid.heights.push_back(usable ? (*height - low_z) : HeightGrid::no_ground);
         free_share += usable ? settings.area.share(points[index].center) : 0.0f;
      }
   }
   free_share /= static_cast<float>(side * side);
   return true;
}

/// \brief where the ground lies that can stop a falling body.
Bounds columnBelow(const Body& body)
{
   return {
      glm::vec3(body.center.x - body.radius, body.center.y - body.radius, -no_limit_mm),
      glm::vec3(body.center.x + body.radius, body.center.y + body.radius, body.top)
   };
}

/// \brief everything that can stand in the area copies go to, the ground itself included; null when that does not matter.
std::unique_ptr<GroundProbe> objectsAbove(
   const Scene& scene,
   const NodeLibrary& library,
   const scatter::Settings& settings,
   const std::vector<Body>& bodies,
   const ObjectBoundsMap* bounds
)
{
   if (!settings.avoid_others)
   {
      return nullptr;
   }
   float reach = 0.0f;
   for (const auto& body : bodies)
   {
      reach = std::max(reach, body.radius * settings.max_size);
   }
   Scene objects = scene;
   const ObjectBoundsMap boxes = (bounds != nullptr) ? *bounds : ObjectBoundsMap{};
   const glm::vec3 middle(settings.area.center, 0.0f);
   const glm::vec3 half(0.5f * settings.area.size + reach, no_limit_mm);
   scenepieces::hideOutside(objects, library, boxes, {middle - half, middle + half});
   return std::make_unique<GroundProbe>(std::move(objects), library, boxes);
}
}  // namespace

namespace placement
{
bool dropToGround(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& object_ids,
   float sink_mm,
   const ObjectBoundsMap* bounds,
   std::vector<Drop>& drops,
   std::string& error
)
{
   Scene result = scene;
   ObjectBoundsMap boxes = (bounds != nullptr) ? *bounds : ObjectBoundsMap{};
   struct Falling
   {
      int id = 0;
      Body body;
   };
   std::vector<Falling> falling;
   for (const int id : object_ids)
   {
      const SceneObject* object = scene.find(id);
      if ((object == nullptr) || (id == 0) || !hasVisibleGeometry(*object))
      {
         error = "object " + std::to_string(id) + " is not a visible shape or group of the scene";
         return false;
      }
      Falling next{id, {}};
      if (!makeBody(generateObjectCode(scene, library, id), object->name, next.body, error))
      {
         return false;
      }
      falling.push_back(std::move(next));
      forgetMovedBoxes(scene, id, boxes);
   }
   std::ranges::stable_sort(falling, {}, [](const Falling& next) { return next.body.bottom; });

   drops.clear();
   Surveyor surveyor;
   for (std::size_t i = 0; i < falling.size(); ++i)
   {
      const int id = falling[i].id;
      Scene ground = result;
      for (std::size_t waiting = i; waiting < falling.size(); ++waiting)
      {
         ground.find(falling[waiting].id)->visible = false;
      }
      const auto groups = result.pathTo(id);
      const bool warped = std::any_of(groups.begin(), groups.end() - 1, [](const SceneObject* group) { return !group->modifiers.empty(); });
      if (!warped)
      {
         scenepieces::hideOutside(ground, library, boxes, columnBelow(falling[i].body));
      }
      GroundProbe probe(std::move(ground), library, boxes);
      Drop drop{id};
      for (int attempt = 0; attempt < (warped ? max_warped_drops : 1); ++attempt)
      {
         Body& body = falling[i].body;
         if ((attempt > 0) && !makeBody(generateObjectCode(result, library, id), result.find(id)->name, body, error))
         {
            return false;
         }
         std::optional<Contact> contact;
         if (!restOn(surveyor, body, &probe, contact, error))
         {
            return false;
         }
         drop.on_floor = !contact;
         if (!contact && !restOn(surveyor, body, nullptr, contact, error))
         {
            return false;
         }
         const float distance = (contact ? contact->lift : -body.bottom) - sink_mm;
         moveUp(result, id, distance);
         drop.moved_mm += distance;
         if (std::abs(distance) < settled_mm)
         {
            break;
         }
      }
      if (!warped)
      {
         const Body& body = falling[i].body;
         const glm::vec3 center = body.center + drop.moved_mm * up;
         boxes[id] = {center - body.radius, center + body.radius};
      }
      drops.push_back(drop);
   }
   scene = std::move(result);
   return true;
}

int scatterOver(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& source_ids,
   int target_id,
   scatter::Settings settings,
   const ObjectBoundsMap* bounds,
   int& placed,
   std::string& error
)
{
   placed = 0;
   scatter::clamp(settings);
   std::vector<Body> bodies;
   Ground ground;
   if (!prepare(scene, library, source_ids, target_id, settings, bodies, ground, error))
   {
      return 0;
   }
   GroundProbe probe(ground.code, ground.name);
   const auto others = objectsAbove(scene, library, settings, bodies, bounds);

   Scatterer scatterer(bodies, settings, ground.box);
   int count = 0;
   if (!scatterer.countCopies(probe, count, error))
   {
      return 0;
   }
   for (int round = 0; (round < max_rounds) && (static_cast<int>(scatterer.placed().size()) < count); ++round)
   {
      if (!scatterer.round(probe, others.get(), static_cast<std::size_t>(count), error))
      {
         return 0;
      }
   }
   std::vector<scatter::Copy> copies;
   for (const auto& candidate : scatterer.placed())
   {
      const Pose& pose = candidate.pose;
      glm::mat4 own = scene.worldMatrix(source_ids[candidate.body]);
      own[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
      glm::mat4 world = glm::translate(glm::mat4(1.0f), pose.position) * glm::mat4(pose.axes);
      world = glm::translate(glm::scale(world, glm::vec3(pose.scale)), -bodies[candidate.body].center) * own;
      copies.push_back({source_ids[candidate.body], world});
   }
   placed = static_cast<int>(copies.size());
   tintCopies(copies, settings);
   const int group = scatter::insertCopies(scene, copies, *ground.operation, library);
   if (group == 0)
   {
      error = "No place on \"" + ground.name + "\" is free, flat and large enough.";
   }
   return group;
}

int scatterField(
   Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& source_ids,
   int target_id,
   scatter::Settings settings,
   const ObjectBoundsMap* bounds,
   int& copies,
   std::string& notes,
   std::string& error
)
{
   copies = 0;
   const int wanted = std::max(settings.count, 1);  // fields have no limit
   scatter::clamp(settings);
   std::vector<Body> bodies;
   Ground ground;
   if (!prepare(scene, library, source_ids, target_id, settings, bodies, ground, error))
   {
      return 0;
   }
   scatter::Field field;
   field.room = glm::vec2(0.0f);
   float start_z = ground.box.max.z;
   for (std::size_t i = 0; i < bodies.size(); ++i)
   {
      const Body& body = bodies[i];
      const float height = body.top - body.bottom;
      field.room = glm::max(field.room, room_reserve * glm::vec2(body.footprint, height));
      start_z = std::max(start_z, ground.box.max.z + 2.0f * body.radius * settings.max_size);
      glm::mat4 own = scene.worldMatrix(source_ids[i]);
      own[3] = glm::vec4(-body.center + glm::vec3(0.0f, 0.0f, 0.5f * height), 1.0f);
      field.originals.push_back({source_ids[i], own});
   }
   const auto others = objectsAbove(scene, library, settings, bodies, bounds);
   float low_z = 0.0f;
   float free_share = 0.0f;
   if (!measureGround(ground, others.get(), settings, start_z, field.ground, low_z, free_share, error))
   {
      return 0;
   }
   const float free_area = free_share * settings.area.size.x * settings.area.size.y / (scatter::density_side_mm * scatter::density_side_mm);
   if (free_area <= 0.0f)
   {
      error = "No place on \"" + ground.name + "\" is free and flat enough.";
      return 0;
   }
   field.ground.simplify(ground_tolerance * field.room.y * settings.min_size);
   field.position = glm::vec3(settings.area.center, low_z);
   // as many copies as without patches, so there have to be more of them within the patches
   const float density = (settings.density > 0.0f) ? settings.density : (static_cast<float>(wanted) / free_area);
   field.density = density / scatter::meanPatchShare(settings);
   copies = static_cast<int>(std::lround(density * free_area));
   const float cell = scatter::density_side_mm / std::sqrt(field.density);
   if (settings.max_size * glm::length(glm::vec2(field.room.x, 0.5f * field.room.y)) > most_cells_per_copy * cell)
   {
      notes = "The copies are too large for so many of them, so the largest are drawn smaller. Ask for fewer or smaller copies.";
   }
   return scatter::insertField(scene, field, settings, *ground.operation, library);
}
}  // namespace placement
