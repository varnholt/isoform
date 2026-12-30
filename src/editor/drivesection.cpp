#include "editor/drivesection.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/geartrain.h"
#include "editor/editorcontext.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* howLabel(DriveKind kind)
{
   switch (kind)
   {
      case DriveKind::Mesh:
         return "Teeth in its teeth";
      case DriveKind::Escapement:
         return "Lets it on in ticks";
      case DriveKind::Swing:
         return "Swung by its ticks";
      default:
         return "On its axle";
   }
}

/// \brief the ways an object can be driven by another one, the most likely first.
std::vector<DriveKind> possibleKinds(const Scene& scene, const NodeLibrary& library, int id, int driver_id)
{
   std::vector<DriveKind> kinds;
   for (const DriveKind kind : {DriveKind::Mesh, DriveKind::Escapement, DriveKind::Swing, DriveKind::Axle})
   {
      if (geartrain::check(scene, library, id, {kind, driver_id}).empty())
      {
         kinds.push_back(kind);
      }
   }
   return kinds;
}

constexpr float angle_speed_degrees = 0.5f;
constexpr float full_turn_degrees = 360.0f;
constexpr auto clock_label = "The time of day";
constexpr float seconds_per_minute = 60.0f;
constexpr float seconds_per_hour = 3600.0f;

/// \brief the usual times of one turn, in seconds.
constexpr std::pair<const char*, float> clock_periods[] = {
   {"24 hours", 86400.0f},
   {"12 hours (hour hand)", 43200.0f},
   {"1 hour (minute hand)", seconds_per_hour},
   {"1 minute (seconds hand)", seconds_per_minute},
};

struct Candidate
{
   int id = 0;
   std::string label;
   Drive drive;
};

/// \brief collects what can drive the object: gears for a gear, and anything whose axle it can sit on.
void collectCandidates(
   const Scene& scene,
   const NodeLibrary& library,
   const SceneObject& driven,
   const SceneObject& parent,
   std::vector<Candidate>& found
)
{
   for (const SceneObject& object : parent.children)
   {
      if (object.kind == SceneObject::Kind::Light)
      {
         continue;
      }
      if (const auto kinds = possibleKinds(scene, library, driven.id, object.id); !kinds.empty())
      {
         Drive drive{kinds.front(), object.id};
         drive.placed_by_hand = isPlacedByDriver(drive);
         found.push_back({object.id, object.name, drive});
      }
      collectCandidates(scene, library, driven, object, found);
   }
}

/// \brief gears first: they are what one looks for, and a big scene holds hundreds of other objects.
std::vector<Candidate> candidatesFor(const Scene& scene, const NodeLibrary& library, const SceneObject& driven)
{
   std::vector<Candidate> found;
   collectCandidates(scene, library, driven, scene.root(), found);
   std::ranges::stable_partition(
      found, [&](const Candidate& entry) { return geartrain::gearSize(*scene.find(entry.id), library).has_value(); }
   );
   return found;
}

/// \brief the driver to pick, or nothing when the choice stayed as it was; a drive of kind None sets the object free.
std::optional<Drive> drawDriver(const EditorContext& context, const SceneObject& object)
{
   const Scene& scene = context.document.scene();
   const SceneObject* driver = hasDriver(object.drive) ? scene.find(object.drive.driver_id) : nullptr;
   const bool clock = (object.drive.kind == DriveKind::Clock);
   std::optional<Drive> picked;
   widgets::rowLabel("Turned by");
   if (ImGui::BeginCombo(
          "##driver", (driver != nullptr) ? driver->name.c_str() : (clock ? clock_label : "Nothing"), ImGuiComboFlags_HeightLarge
       ))
   {
      if (ImGui::Selectable("Nothing", object.drive.kind == DriveKind::None))
      {
         picked = Drive{};
      }
      if (ImGui::Selectable(clock_label, clock))
      {
         picked = clock ? object.drive : Drive{DriveKind::Clock};
      }
      for (const Candidate& candidate : candidatesFor(scene, context.library, object))
      {
         ImGui::PushID(candidate.id);
         if (ImGui::Selectable(candidate.label.c_str(), candidate.id == object.drive.driver_id))
         {
            picked = candidate.drive;
         }
         ImGui::PopID();
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "The object that turns this one. A gear runs with its teeth in the other gear's teeth: it moves to the right distance\n"
      "and takes the same module. Anything else sits on the other object's axle, e.g. a hand on a wheel.\n"
      "The time of day turns an object like a clock hand, and what it points at with Turn 0 is midnight."
   );
   return picked;
}

/// \brief the time of day pictures and films start at, as hours, minutes and seconds.
bool drawPictureTime(Animation& animation)
{
   const float hours = std::floor(animation.time_of_day / seconds_per_hour);
   const float minutes = std::floor((animation.time_of_day - hours * seconds_per_hour) / seconds_per_minute);
   float parts[3] = {hours, minutes, animation.time_of_day - hours * seconds_per_hour - minutes * seconds_per_minute};
   widgets::NumberSpec spec;
   spec.format = "%02.0f";
   spec.speed = 0.1f;
   spec.step = 1.0f;
   spec.min_value = 0.0f;
   spec.max_value = 59.0f;
   widgets::rowLabel("Pictures at");
   const bool changed = widgets::numberValue("##picture_time", parts, 3, spec);
   widgets::tooltip("The time of day pictures show and films start at: hours, minutes, seconds");
   if (changed)
   {
      animation.time_of_day = std::min(parts[0], 23.0f) * seconds_per_hour + parts[1] * seconds_per_minute + parts[2];
   }
   return changed;
}

/// \brief the settings of an object the time of day turns; returns true when something changed.
bool drawClock(EditorContext& context, SceneObject& object)
{
   Drive& drive = object.drive;
   Animation& animation = context.document.scene().animation;
   bool changed = false;
   const auto* usual = std::ranges::find(clock_periods, drive.period_seconds, &std::pair<const char*, float>::second);
   widgets::rowLabel("One turn in");
   if (ImGui::BeginCombo("##period", (usual != std::end(clock_periods)) ? usual->first : "Another time"))
   {
      for (const auto& [name, seconds] : clock_periods)
      {
         if (ImGui::Selectable(name, seconds == drive.period_seconds))
         {
            drive.period_seconds = seconds;
            changed = true;
         }
      }
      ImGui::EndCombo();
   }
   widgets::NumberSpec seconds;
   seconds.format = "%.0f s";
   seconds.step = 1.0f;
   seconds.min_value = 1.0f;
   seconds.max_value = FLT_MAX;
   widgets::rowLabel("Seconds");
   changed = widgets::numberValue("##period_seconds", &drive.period_seconds, 1, seconds) || changed;
   widgets::tooltip("The time of one turn in seconds, for anything else than the usual hands");
   widgets::NumberSpec ticks;
   ticks.format = "%.0f";
   ticks.speed = 0.05f;
   ticks.step = 1.0f;
   ticks.min_value = 0.0f;
   ticks.max_value = 60.0f;
   widgets::rowLabel("Ticks a second");
   changed = widgets::numberValue("##ticks", &drive.ticks_per_second, 1, ticks) || changed;
   widgets::tooltip("0 moves evenly, 1 jumps once a second like a quartz clock, 6 or 8 trembles on like a mechanical watch");
   widgets::rowLabel("Backwards");
   changed = ImGui::Checkbox("##clock_flipped", &drive.flipped) || changed;
   widgets::tooltip("Turns the other way than a clock hand seen from the end of the axle (the object's Z axis)");
   changed = drawPictureTime(animation) || changed;
   widgets::rowLabel("Show now");
   if (ImGui::Checkbox("##live_clock", &context.live_clock) || (changed && !context.live_clock))
   {
      context.document.showWithoutUndo([&](Scene& scene) { geartrain::showTime(scene, context.library, scene.animation.time_of_day); });
   }
   widgets::tooltip(
      "Shows this computer's time here, once a second; off, the time of the pictures, which also runs on in the timeline.\n"
      "The Shadertoy export always shows the viewer's time"
   );
   return changed;
}

/// \brief how and where a driven object sits; returns true when something changed.
bool drawPlace(EditorContext& context, SceneObject& object)
{
   bool changed = false;
   Drive& drive = object.drive;
   const Scene& scene = context.document.scene();
   if (const auto kinds = possibleKinds(scene, context.library, object.id, drive.driver_id); kinds.size() > 1)
   {
      widgets::rowLabel("How");
      if (ImGui::BeginCombo("##how", howLabel(drive.kind)))
      {
         for (const DriveKind kind : kinds)
         {
            if (ImGui::Selectable(howLabel(kind), kind == drive.kind) && (kind != drive.kind))
            {
               drive.kind = kind;
               drive.placed_by_hand = isPlacedByDriver(drive);
               changed = true;
            }
         }
         ImGui::EndCombo();
      }
      widgets::tooltip(
         "Teeth in its teeth: beside it, turning the other way. On its axle: turning with it, e.g. a pendulum on an anchor.\n"
         "Lets it on in ticks: an anchor on an escape wheel, which makes the whole train tick. Swung by its ticks: a balance\n"
         "wheel, which stays where you put it."
      );
   }
   if (drive.kind == DriveKind::Swing)
   {
      widgets::NumberSpec swing;
      swing.format = "%.0f\xc2\xb0";
      swing.step = 5.0f;
      swing.min_value = 0.0f;
      swing.max_value = 330.0f;
      widgets::rowLabel("Swings");
      changed = widgets::numberValue("##swing", &drive.swing_degrees, 1, swing) || changed;
      widgets::tooltip("How far it swings to each side");
      widgets::fittedText("It " + geartrain::describe(scene, context.library, object.id) + ".");
      return changed;
   }
   widgets::NumberSpec angle;
   angle.format = "%.1f\xc2\xb0";
   angle.speed = angle_speed_degrees;
   angle.step = 1.0f;
   widgets::rowLabel("Angle");
   changed = widgets::numberValue("##drive_angle", &drive.angle_degrees, 1, angle) || changed;
   widgets::tooltip(
      (drive.kind != DriveKind::Axle) ? "Where round the driving wheel it sits; you can also drag it round in the viewport"
                                      : "How this object points while the first wheel of the train is at Turn 0, e.g. to set a hand to 12"
   );
   widgets::rowLabel("Along axle");
   changed = widgets::lengthValue("##drive_offset", &drive.offset, 1, context.settings.display_unit, -FLT_MAX, FLT_MAX) || changed;
   widgets::tooltip("How far this object is moved along the driver's axle");
   if (drive.kind != DriveKind::Escapement)
   {
      widgets::rowLabel("Turned over");
      changed = ImGui::Checkbox("##drive_flipped", &drive.flipped) || changed;
      widgets::tooltip("The object faces the other way along the axle");
   }
   widgets::fittedText("It " + geartrain::describe(scene, context.library, object.id) + ".");
   return changed;
}

/// \brief keys one even turn over the whole animation.
void keepTurning(Scene& scene, const SceneObject& object)
{
   Animation& animation = scene.animation;
   const float start = object.transform.turn_degrees;
   std::erase_if(animation.tracks, [&](const AnimationTrack& track) { return (track.object_id == object.id) && (track.target == "turn"); });
   animation::setKey(animation, object.id, "turn", 0.0f, {start, 0.0f, 0.0f}, Interpolation::Linear);
   animation::setKey(animation, object.id, "turn", animation.duration, {start + full_turn_degrees, 0.0f, 0.0f}, Interpolation::Linear);
}

/// \brief buttons that add a wheel to a gear, and one that sets a free object turning.
void drawActions(EditorContext& context, const SceneObject& object)
{
   Document& document = context.document;
   Scene& scene = document.scene();
   const int id = object.id;
   int added = 0;
   if (object.drive.kind == DriveKind::None)
   {
      if (ImGui::Button(ICON_FA_ROTATE "  Turn once", {-FLT_MIN, 0}))
      {
         keepTurning(scene, object);
         document.touch();
      }
      widgets::tooltip(
         "Keys one even turn over the length of the animation, with everything this object drives. Change the Turn key at the\n"
         "end in the timeline for more turns, or a negative one for the other way."
      );
   }
   if (geartrain::gearSize(object, context.library))
   {
      if (ImGui::Button(ICON_FA_GEARS "  Add gear beside it", {-FLT_MIN, 0}))
      {
         added = geartrain::addDrivenCopy(scene, context.library, id, DriveKind::Mesh);
      }
      widgets::tooltip("Adds a gear whose teeth run in the teeth of this one; then set its teeth and drag it round");
      if (ImGui::Button(ICON_FA_LAYER_GROUP "  Add gear on its axle", {-FLT_MIN, 0}))
      {
         added = geartrain::addDrivenCopy(scene, context.library, id, DriveKind::Axle);
      }
      widgets::tooltip("Adds a gear on top of this one that turns with it, for the next step of a gear train");
   }
   if (added != 0)
   {
      document.select(added);
      document.touch();
   }
}
}  // namespace

void drivesection::draw(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Gears and axles");
   ImGui::PushID("drive");
   const auto picked = drawDriver(context, object);
   bool changed = false;
   if (picked)
   {
      const auto problem = geartrain::connect(context.document.scene(), context.library, object.id, *picked);
      changed = problem.empty();
   }
   if (hasDriver(object.drive))
   {
      changed = drawPlace(context, object) || changed;
   }
   else if (object.drive.kind == DriveKind::Clock)
   {
      changed = drawClock(context, object) || changed;
   }
   if (changed)
   {
      context.document.touch();
   }
   drawActions(context, object);  // last: adding a gear moves the objects in memory
   ImGui::PopID();
}
