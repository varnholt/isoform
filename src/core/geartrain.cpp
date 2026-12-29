#include "core/geartrain.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <iterator>
#include <utility>
#include <vector>

#include "core/scene.h"

namespace
{
constexpr auto teeth_parameter = "teeth";
constexpr auto module_parameter = "gear_module";
constexpr auto thickness_parameter = "thickness";
constexpr float same_length = 1e-4f;   // millimetres; smaller corrections are rounding, not a change
constexpr float same_degrees = 1e-3f;  // degrees
constexpr float same_module = 1e-6f;
constexpr double full_turn = 360.0;
constexpr double half_turn = 180.0;

constexpr std::pair<DriveKind, const char*> drive_kind_names[] = {
   {DriveKind::Mesh, "mesh"},
   {DriveKind::Axle, "axle"},
   {DriveKind::Clock, "clock"},
};

/// \brief returns which value of the shape belongs to a parameter, or nothing when it has no such parameter.
std::optional<std::size_t> valueIndex(const SceneObject& object, const NodeLibrary& library, const char* name)
{
   const NodeType* type = (object.kind == SceneObject::Kind::Shape) ? library.find(object.shape.type_id) : nullptr;
   if (type == nullptr)
   {
      return std::nullopt;
   }
   const auto found = std::ranges::find(type->parameters, name, &ParameterSpec::name);
   const auto index = static_cast<std::size_t>(found - type->parameters.begin());
   return (index < std::min(type->parameters.size(), object.shape.values.size())) ? std::optional(index) : std::nullopt;
}

/// \brief returns a length of the shape by the parameter's name, or nothing.
std::optional<float> shapeLength(const SceneObject& object, const NodeLibrary& library, const char* name)
{
   const auto index = valueIndex(object, library, name);
   return index ? std::optional(object.shape.values[*index].x) : std::nullopt;
}

/// \brief where an object stands in the world without its own turn.
struct Seat
{
   glm::mat3 axes{1.0f};  //!< unit axes; the object turns about the third
   glm::vec3 position{0.0f};
   float scale = 1.0f;
};

glm::mat3 unitAxes(const glm::mat4& matrix)
{
   return {glm::normalize(glm::vec3(matrix[0])), glm::normalize(glm::vec3(matrix[1])), glm::normalize(glm::vec3(matrix[2]))};
}

glm::mat4 parentWorld(const Scene& scene, int id)
{
   const auto path = scene.pathTo(id);
   return (path.size() > 1) ? scene.worldMatrix(path[path.size() - 2]->id) : glm::mat4(1.0f);
}

Seat seatOf(const Scene& scene, const SceneObject& object)
{
   Transform unturned = object.transform;
   unturned.turn_degrees = 0.0f;
   const glm::mat4 world = parentWorld(scene, object.id) * unturned.toParent();
   return {unitAxes(world), glm::vec3(world[3]), glm::length(glm::vec3(world[0]))};
}

glm::mat3 rotationAbout(const glm::vec3& axis, float degrees)
{
   return glm::mat3(glm::rotate(glm::mat4(1.0f), glm::radians(degrees), axis));
}

/// \brief true when id is the object or inside it.
bool holds(const SceneObject& object, int id)
{
   return (object.id == id) || std::ranges::any_of(object.children, [id](const SceneObject& child) { return holds(child, id); });
}

struct GearPair
{
   geartrain::GearSize driver;
   geartrain::GearSize driven;
};

std::optional<GearPair> gearPair(const SceneObject& driver, const SceneObject& driven, const NodeLibrary& library)
{
   const auto first = geartrain::gearSize(driver, library);
   const auto second = geartrain::gearSize(driven, library);
   return (first && second) ? std::optional(GearPair{*first, *second}) : std::nullopt;
}

/// \brief how a driven object turns, from how its driver turns.
geartrain::TurnLaw
lawBehind(const geartrain::TurnLaw& driver_law, const SceneObject& driver, const SceneObject& driven, const NodeLibrary& library)
{
   const Drive& drive = driven.drive;
   // on an axle the angle is the one the object shows while the first wheel stands at 0, so hands can be set; where the
   // teeth of the wheels in between happened to fall in place does not turn it
   geartrain::TurnLaw law{driver_law.root_id, driver_law.ratio, 0.0};
   if (const auto gears = gearPair(driver, driven, library); gears && (drive.kind == DriveKind::Mesh))
   {
      const double ratio = -static_cast<double>(gears->driver.teeth) / gears->driven.teeth;
      const double angle = drive.angle_degrees;
      law.ratio = ratio * driver_law.ratio;
      // where a tooth of the driver points at the driven gear, a gap of the driven gear has to look back at it
      law.offset_degrees = angle + half_turn - half_turn / gears->driven.teeth + ratio * (driver_law.offset_degrees - angle);
   }
   if (drive.flipped)
   {
      law.ratio = -law.ratio;
      law.offset_degrees = -law.offset_degrees;
   }
   return law;
}

/// \brief puts a meshing gear back beside the driver when it was put above or below its teeth.
void keepTeethTogether(float driver_thickness, float driven_thickness, Drive& drive)
{
   const float bottom = drive.flipped ? (drive.offset - driven_thickness) : drive.offset;
   if ((bottom >= driver_thickness) || (bottom + driven_thickness <= 0.0f))
   {
      drive.offset = drive.flipped ? driven_thickness : 0.0f;
   }
}

/// \brief reads angle, offset and facing from where the object was put by hand.
void readPlace(const Seat& driver, const Seat& driven, Drive& drive)
{
   const glm::vec3 away = driven.position - driver.position;
   drive.offset = glm::dot(away, driver.axes[2]);
   constexpr float facing_away = -0.5f;  // a gear that only leans is set upright, not turned over
   drive.flipped = glm::dot(driven.axes[2], driver.axes[2]) < facing_away;
   const glm::vec3 direction = (drive.kind == DriveKind::Mesh) ? away : driven.axes[0];
   const glm::vec2 flat(glm::dot(direction, driver.axes[0]), glm::dot(direction, driver.axes[1]));
   if (glm::length(flat) > same_length)
   {
      drive.angle_degrees = glm::degrees(std::atan2(flat.y, flat.x));
   }
   drive.placed_by_hand = false;
}

/// \brief the seat a driven object belongs at.
Seat drivenSeat(const Seat& driver, const Drive& drive, float centre_distance)
{
   Seat seat = driver;
   const float angle = glm::radians(drive.angle_degrees);
   seat.position += drive.offset * driver.axes[2];
   if (drive.kind == DriveKind::Mesh)
   {
      seat.position += centre_distance * (std::cos(angle) * driver.axes[0] + std::sin(angle) * driver.axes[1]);
   }
   else
   {
      seat.axes = seat.axes * rotationAbout({0.0f, 0.0f, 1.0f}, drive.angle_degrees);
   }
   if (drive.flipped)
   {
      seat.axes = seat.axes * rotationAbout({1.0f, 0.0f, 0.0f}, static_cast<float>(half_turn));
   }
   return seat;
}

/// \brief sets a value when it is off by more than rounding; returns whether it was.
bool correct(glm::vec3& value, const glm::vec3& wanted, float tolerance)
{
   if (glm::length(value - wanted) <= tolerance)
   {
      return false;
   }
   value = wanted;
   return true;
}

/// \brief turns a driven object as the first wheel of its train stands now.
bool turnWithTrain(const Scene& scene, const NodeLibrary& library, SceneObject& object)
{
   const auto law = geartrain::turnLaw(scene, library, object.id);
   if (!law)
   {
      return false;
   }
   const auto turn = static_cast<float>(law->offset_degrees + law->ratio * scene.find(law->root_id)->transform.turn_degrees);
   const bool changed = std::abs(object.transform.turn_degrees - turn) > same_degrees;
   object.transform.turn_degrees = turn;
   return changed;
}

/// \brief moves and turns one driven object to its driver, which must be settled already.
bool place(Scene& scene, const NodeLibrary& library, const SceneObject& driver, SceneObject& driven)
{
   Drive& drive = driven.drive;
   const Seat driver_seat = seatOf(scene, driver);
   const Seat current = seatOf(scene, driven);
   const Drive before = drive;
   if (drive.placed_by_hand)
   {
      readPlace(driver_seat, current, drive);
      const auto driver_thickness = shapeLength(driver, library, thickness_parameter);
      const auto driven_thickness = shapeLength(driven, library, thickness_parameter);
      if ((drive.kind == DriveKind::Mesh) && driver_thickness && driven_thickness)
      {
         keepTeethTogether(*driver_thickness * driver_seat.scale, *driven_thickness * current.scale, drive);
      }
   }
   bool changed = !(drive == before);

   float centre_distance = 0.0f;
   if (const auto gears = gearPair(driver, driven, library); gears && (drive.kind == DriveKind::Mesh))
   {
      const float world_module = gears->driver.module * driver_seat.scale;
      centre_distance = 0.5f * world_module * static_cast<float>(gears->driver.teeth + gears->driven.teeth);
      const float own_module = world_module / current.scale;
      changed = changed || (std::abs(gears->driven.module - own_module) > same_module * own_module);
      driven.shape.values[*valueIndex(driven, library, module_parameter)].x = own_module;
   }

   const Seat seat = drivenSeat(driver_seat, drive, centre_distance);
   const glm::mat4 parent = parentWorld(scene, driven.id);
   Transform& transform = driven.transform;
   const auto position = glm::vec3(glm::inverse(parent) * glm::vec4(seat.position, 1.0f));
   changed = correct(transform.position, position, same_length) || changed;
   // angles that name the same rotation differ in many ways, so the axes are compared
   if (glm::length(seat.axes[0] - current.axes[0]) + glm::length(seat.axes[2] - current.axes[2]) > glm::radians(same_degrees))
   {
      transform.rotation_degrees = Transform::fromMatrix(glm::mat4(glm::transpose(unitAxes(parent)) * seat.axes)).rotation_degrees;
      changed = true;
   }
   return turnWithTrain(scene, library, driven) || changed;
}

bool followsClock(const Drive& drive)
{
   return drive.kind == DriveKind::Clock;
}

/// \brief collects the objects whose drive is wanted, from an object down.
template <typename Object>
void collectBy(Object& object, bool (*wanted)(const Drive&), std::vector<Object*>& found)
{
   if (wanted(object.drive))
   {
      found.push_back(&object);
   }
   for (auto& child : object.children)
   {
      collectBy(child, wanted, found);
   }
}

/// \brief calls visit(driver, driven) for every driven object, each after its own driver. An object whose driver is
/// missing, or in a ring of drivers, goes to orphan(driven).
template <typename Visit, typename Orphan>
void inDriveOrder(Scene& scene, const Visit& visit, const Orphan& orphan)
{
   std::vector<SceneObject*> waiting;
   collectBy(scene.root(), hasDriver, waiting);
   while (!waiting.empty())
   {
      const auto is_waiting = [&](int id)
      { return std::ranges::any_of(waiting, [id](const SceneObject* entry) { return entry->id == id; }); };
      const auto next = std::ranges::find_if(waiting, [&](const SceneObject* entry) { return !is_waiting(entry->drive.driver_id); });
      if (next == waiting.end())
      {
         std::ranges::for_each(waiting, [&](SceneObject* entry) { orphan(*entry); });
         return;
      }
      SceneObject& driven = **next;
      waiting.erase(next);
      if (SceneObject* driver = scene.find(driven.drive.driver_id); driver != nullptr)
      {
         visit(*driver, driven);
      }
      else
      {
         orphan(driven);
      }
   }
}

/// \brief the turn of an object that follows the clock; midnight is 0. The Shadertoy export has the same rule.
double clockTurn(const Drive& drive, double seconds)
{
   const double shown = (drive.ticks_per_second > 0.0f) ? (std::floor(seconds * drive.ticks_per_second) / drive.ticks_per_second) : seconds;
   const double turns = shown / drive.period_seconds;
   return drive.flipped ? (full_turn * turns) : (-full_turn * turns);
}

/// \brief turns every driven object as its driver stands now and leaves its place alone.
void turnDriven(Scene& scene, const NodeLibrary& library)
{
   inDriveOrder(scene, [&](SceneObject&, SceneObject& driven) { turnWithTrain(scene, library, driven); }, [](SceneObject&) {});
}
}  // namespace

bool hasDriver(const Drive& drive)
{
   return (drive.kind == DriveKind::Mesh) || (drive.kind == DriveKind::Axle);
}

const char* driveKindName(DriveKind kind)
{
   const auto* found = std::ranges::find(drive_kind_names, kind, &std::pair<DriveKind, const char*>::first);
   return (found != std::end(drive_kind_names)) ? found->second : "none";
}

std::optional<DriveKind> driveKindFromName(const std::string& name)
{
   const auto* found = std::ranges::find_if(drive_kind_names, [&](const auto& entry) { return name == entry.second; });
   return (found != std::end(drive_kind_names)) ? std::optional(found->first) : std::nullopt;
}

namespace geartrain
{
std::optional<GearSize> gearSize(const SceneObject& object, const NodeLibrary& library)
{
   const auto teeth_index = valueIndex(object, library, teeth_parameter);
   const auto module_index = valueIndex(object, library, module_parameter);
   if (!teeth_index || !module_index || (object.shape.values[*module_index].x <= 0.0f))
   {
      return std::nullopt;
   }
   constexpr int fewest_teeth = 3;  // the same rule as the gear's own code
   const auto teeth = static_cast<int>(std::floor(object.shape.values[*teeth_index].x + 0.5f));
   return GearSize{std::max(teeth, fewest_teeth), object.shape.values[*module_index].x};
}

std::string check(const Scene& scene, const NodeLibrary& library, int id, const Drive& drive)
{
   const SceneObject* driven = scene.find(id);
   const SceneObject* driver = scene.find(drive.driver_id);
   if ((id == 0) || (driven == nullptr))
   {
      return "there is no object with id " + std::to_string(id);
   }
   if (drive.kind == DriveKind::Clock)
   {
      return (drive.period_seconds > 0.0f) ? std::string() : "one turn must take longer than 0 seconds";
   }
   if ((drive.driver_id == 0) || (driver == nullptr))
   {
      return "there is no object with id " + std::to_string(drive.driver_id);
   }
   if (holds(*driver, id) || holds(*driven, drive.driver_id))
   {
      return "an object cannot be driven by itself, by its own group or by something inside it";
   }
   if ((drive.kind == DriveKind::Mesh) && !gearPair(*driver, *driven, library))
   {
      return "teeth can only run in teeth: both objects must be gears";
   }
   std::vector<int> chain{id};
   for (int above = drive.driver_id; above != 0;)
   {
      if (std::ranges::find(chain, above) != chain.end())
      {
         return "\"" + driver->name + "\" is already driven by \"" + driven->name + "\"";
      }
      chain.push_back(above);
      const SceneObject* object = scene.find(above);
      above = ((object != nullptr) && hasDriver(object->drive)) ? object->drive.driver_id : 0;
   }
   return {};
}

std::string connect(Scene& scene, const NodeLibrary& library, int id, const Drive& drive)
{
   if (drive.kind != DriveKind::None)
   {
      if (const auto problem = check(scene, library, id, drive); !problem.empty())
      {
         return problem;
      }
   }
   SceneObject* object = scene.find(id);
   if ((id == 0) || (object == nullptr))
   {
      return "there is no object with id " + std::to_string(id);
   }
   object->drive = drive;
   settle(scene, library);
   showTime(scene, library, scene.animation.time_of_day);
   return {};
}

int addDrivenCopy(Scene& scene, const NodeLibrary& library, int id, DriveKind kind)
{
   SceneObject* parent = scene.parentOf(id);
   if (parent == nullptr)
   {
      return 0;
   }
   SceneObject copy = scene.duplicate(id);
   copy.transform.turn_degrees = 0.0f;
   copy.drive = {kind, id};
   if (kind == DriveKind::Axle)
   {
      // the copy sits on top of the original, not inside it
      copy.drive.offset = shapeLength(copy, library, thickness_parameter).value_or(0.0f) * copy.transform.scale.z;
   }
   const auto place_in_parent = std::ranges::find(parent->children, id, &SceneObject::id) - parent->children.begin();
   const int copy_id = scene.insert(std::move(copy), parent->id, static_cast<int>(place_in_parent) + 1);
   if (!check(scene, library, copy_id, scene.find(copy_id)->drive).empty())
   {
      scene.remove(copy_id);
      return 0;
   }
   settle(scene, library);
   return copy_id;
}

std::string describe(const Scene& scene, const NodeLibrary& library, int id)
{
   const SceneObject* driven = scene.find(id);
   if ((driven == nullptr) || (driven->drive.kind == DriveKind::None) || !check(scene, library, id, driven->drive).empty())
   {
      return "turns on its own";
   }
   if (driven->drive.kind == DriveKind::Clock)
   {
      return "follows the time of day";
   }
   const SceneObject& driver = *scene.find(driven->drive.driver_id);
   if (driven->drive.kind == DriveKind::Axle)
   {
      return "turns with " + driver.name;
   }
   const auto gears = gearPair(driver, *driven, library);
   const double ratio = static_cast<double>(gears->driver.teeth) / gears->driven.teeth;
   char speed[64];
   if (gears->driver.teeth == gears->driven.teeth)
   {
      std::snprintf(speed, sizeof(speed), "as fast as ");
   }
   else
   {
      std::snprintf(
         speed, sizeof(speed), "%.4g times %s ", (ratio > 1.0) ? ratio : (1.0 / ratio), (ratio > 1.0) ? "faster than" : "slower than"
      );
   }
   return "turns " + std::string(speed) + driver.name + ", the other way";
}

bool settle(Scene& scene, const NodeLibrary& library)
{
   bool changed = false;
   const auto drop = [&](SceneObject& driven)
   {
      driven.drive = {};
      changed = true;
   };
   const auto settle_one = [&](SceneObject& driver, SceneObject& driven)
   {
      if (!check(scene, library, driven.id, driven.drive).empty())
      {
         drop(driven);
         return;
      }
      changed = place(scene, library, driver, driven) || changed;
   };
   inDriveOrder(scene, settle_one, drop);
   return changed;
}

bool hasClock(const Scene& scene)
{
   std::vector<const SceneObject*> clocks;
   collectBy(scene.root(), followsClock, clocks);
   return !clocks.empty();
}

bool clockMoved(const Scene& scene, double seconds)
{
   constexpr double visible_degrees = 0.2;
   std::vector<const SceneObject*> clocks;
   collectBy(scene.root(), followsClock, clocks);
   return std::ranges::any_of(
      clocks,
      [&](const SceneObject* object)
      { return std::abs(clockTurn(object->drive, seconds) - object->transform.turn_degrees) > visible_degrees; }
   );
}

void showTime(Scene& scene, const NodeLibrary& library, double seconds)
{
   std::vector<SceneObject*> clocks;
   collectBy(scene.root(), followsClock, clocks);
   for (SceneObject* object : clocks)
   {
      object->transform.turn_degrees = static_cast<float>(clockTurn(object->drive, seconds));
   }
   turnDriven(scene, library);
}

double secondsSinceMidnight()
{
   using namespace std::chrono;
   const auto now = system_clock::now();
   const std::time_t whole = system_clock::to_time_t(now);
   const std::tm local = *std::localtime(&whole);
   const double fraction = duration<double>(now - system_clock::from_time_t(whole)).count();
   return 3600.0 * local.tm_hour + 60.0 * local.tm_min + local.tm_sec + fraction;
}

std::vector<int> turnedByOthers(const Scene& scene)
{
   std::vector<const SceneObject*> driven;
   collectBy(scene.root(), +[](const Drive& drive) { return drive.kind != DriveKind::None; }, driven);
   std::vector<int> ids;
   std::ranges::transform(driven, std::back_inserter(ids), &SceneObject::id);
   return ids;
}

std::optional<TurnLaw> turnLaw(const Scene& scene, const NodeLibrary& library, int id)
{
   const SceneObject* driven = scene.find(id);
   if ((driven == nullptr) || !hasDriver(driven->drive) || !check(scene, library, id, driven->drive).empty())
   {
      return std::nullopt;
   }
   const SceneObject& driver = *scene.find(driven->drive.driver_id);
   const TurnLaw driver_law = turnLaw(scene, library, driver.id).value_or(TurnLaw{driver.id, 1.0, 0.0});
   return lawBehind(driver_law, driver, *driven, library);
}
}  // namespace geartrain
