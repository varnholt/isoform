#include "editor/drivesection.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <optional>
#include <string>
#include <vector>

#include "core/geartrain.h"
#include "editor/editorcontext.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float angle_speed_degrees = 0.5f;
constexpr float full_turn_degrees = 360.0f;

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
      const bool gears = geartrain::gearSize(object, library) && geartrain::gearSize(driven, library);
      Drive drive{gears ? DriveKind::Mesh : DriveKind::Axle, object.id};
      drive.placed_by_hand = true;
      if (geartrain::check(scene, library, driven.id, drive).empty())
      {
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
   const SceneObject* driver = (object.drive.kind != DriveKind::None) ? scene.find(object.drive.driver_id) : nullptr;
   std::optional<Drive> picked;
   widgets::rowLabel("Turned by");
   if (ImGui::BeginCombo("##driver", (driver != nullptr) ? driver->name.c_str() : "Nothing", ImGuiComboFlags_HeightLarge))
   {
      if (ImGui::Selectable("Nothing", driver == nullptr))
      {
         picked = Drive{};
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
      "and takes the same module. Anything else sits on the other object's axle, e.g. a hand on a wheel."
   );
   return picked;
}

const char* howLabel(DriveKind kind)
{
   return (kind == DriveKind::Mesh) ? "Teeth in its teeth" : "On its axle";
}

/// \brief how and where a driven object sits; returns true when something changed.
bool drawPlace(EditorContext& context, SceneObject& object)
{
   bool changed = false;
   Drive& drive = object.drive;
   const Scene& scene = context.document.scene();
   const SceneObject* driver = scene.find(drive.driver_id);
   if ((driver != nullptr) && geartrain::gearSize(*driver, context.library) && geartrain::gearSize(object, context.library))
   {
      widgets::rowLabel("How");
      if (ImGui::BeginCombo("##how", howLabel(drive.kind)))
      {
         for (const DriveKind kind : {DriveKind::Mesh, DriveKind::Axle})
         {
            if (ImGui::Selectable(howLabel(kind), kind == drive.kind) && (kind != drive.kind))
            {
               drive.kind = kind;
               changed = true;
            }
         }
         ImGui::EndCombo();
      }
      widgets::tooltip("Teeth in its teeth: beside it, turning the other way. On its axle: turning with it.");
   }
   widgets::NumberSpec angle;
   angle.format = "%.1f\xc2\xb0";
   angle.speed = angle_speed_degrees;
   angle.step = 1.0f;
   widgets::rowLabel("Angle");
   changed = widgets::numberValue("##drive_angle", &drive.angle_degrees, 1, angle) || changed;
   widgets::tooltip(
      (drive.kind == DriveKind::Mesh) ? "Where round the driving gear this gear sits; you can also drag it round in the viewport"
                                      : "How this object points while the first wheel of the train is at Turn 0, e.g. to set a hand to 12"
   );
   widgets::rowLabel("Along axle");
   changed = widgets::lengthValue("##drive_offset", &drive.offset, 1, context.settings.display_unit, -FLT_MAX, FLT_MAX) || changed;
   widgets::tooltip("How far this object is moved along the driver's axle");
   widgets::rowLabel("Turned over");
   changed = ImGui::Checkbox("##drive_flipped", &drive.flipped) || changed;
   widgets::tooltip("The object faces the other way along the axle");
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
   if (object.drive.kind != DriveKind::None)
   {
      changed = drawPlace(context, object) || changed;
   }
   if (changed)
   {
      context.document.touch();
   }
   drawActions(context, object);  // last: adding a gear moves the objects in memory
   ImGui::PopID();
}
