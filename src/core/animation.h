#ifndef ANIMATION_H
#define ANIMATION_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/camerashot.h"
class NodeLibrary;
class Scene;
struct SceneObject;

/// \brief how a track moves from one key to the next.
enum class Interpolation
{
   Linear,  //!< at an even speed
   Smooth,  //!< eases out of a key and into the next (smoothstep)
   Step,    //!< holds a key's value until the next key
};

/// \brief the name of an interpolation in scene files, the command line and the MCP tools, and back.
const char* interpolationName(Interpolation interpolation);
std::optional<Interpolation> interpolationFromName(const std::string& name);

/// \brief one value at one moment; unused components of a number or a 2D value are 0.
struct AnimationKey
{
   float time = 0.0f;  //!< seconds from the start
   glm::vec3 value{0.0f};

   bool operator==(const AnimationKey&) const = default;
};

/// \brief the keys of one animated value of one object.
///
/// A target names the value:
///   - "position", "rotation", "scale": the object's transform (millimetres, degrees, factors)
///   - "turn": the object's turn about its own Z axis, degrees; the gears and hands it drives turn along (geartrain)
///   - "shape.<parameter>", "operation.<parameter>": a parameter of the object's shape or boolean, by its name
///   - "modifier.<index>.<parameter>": a parameter of a modifier, index 0 at the bottom of the stack
///   - "material.<layer>.<parameter>": a parameter of a material layer's look, layer 0 at the bottom
///   - "material.<layer>.amount", "material.<layer>.mask.<parameter>": how strongly a layer above the base covers
///     the layers below it, and a parameter of its mask
///   - "pose.<ball>": the rotation of a Skeleton ball (index from 0), which turns the balls hanging from it
/// Number, 2D and 3D parameters and switches can be animated (a switch is on while its value is above 0.5); lists
/// cannot. A light's colour is "light.color" (brighter than 1 makes it stronger, 0 switches it off); its numbers are
/// "light.intensity", "light.range", "light.hotspot", "light.falloff" and "light.softness" (the spot angles in degrees).
struct AnimationTrack
{
   int object_id = 0;
   std::string target;
   Interpolation interpolation = Interpolation::Smooth;
   std::vector<AnimationKey> keys;  //!< sorted by time, at least one

   bool operator==(const AnimationTrack&) const = default;
};

/// \brief the keyframes of a scene. The editor plays them, and the Shadertoy export plays them through iTime.
struct Animation
{
   static constexpr float min_duration = 0.1f;  //!< seconds

   float duration = 4.0f;  //!< seconds; playback wraps around (loop) or stops here
   bool loop = true;
   /// seconds since midnight at the start of the animation, for pictures and films of what follows the clock; the
   /// default is 10:08:20, where a watch shows its face best
   float time_of_day = 36500.0f;
   std::vector<AnimationTrack> tracks;
   std::vector<CameraKey> camera;  //!< sorted by time; empty: pictures frame the model

   bool operator==(const Animation&) const = default;
};

namespace animation
{
/// \brief two keys closer than this in time are the same key, seconds.
constexpr float same_time = 1e-3f;

/// \brief returns the scene time shown at a playback time: wrapped into the duration when looping, else held at its end.
float sceneTime(const Animation& animation, float seconds);

/// \brief true when keys or the clock move anything in the scene.
bool moves(const Scene& scene);

/// \brief returns a track's value at a scene time: the first key's before it, the last key's after it.
glm::vec3 evaluate(const AnimationTrack& track, float time);

/// \brief returns the track of a value, or nullptr.
const AnimationTrack* findTrack(const Animation& animation, int object_id, const std::string& target);

/// \brief returns the value a target names in an object, or nothing when the object has no such value; unused
/// components are 0. components is set to how many components the value uses (1 to 3).
std::optional<glm::vec3> targetValue(SceneObject& object, const std::string& target, const NodeLibrary& library, int* components = nullptr);

/// \brief returns every target of an object that can be animated, in a stable order.
std::vector<std::string> targetsOf(const SceneObject& object, const NodeLibrary& library);

/// \brief sets every animated value of the scene to its value at a scene time, and what follows the clock to the time of
/// day then; tracks of missing objects or values
/// are skipped.
void apply(Scene& scene, const NodeLibrary& library, float time);

/// \brief adds a key, or replaces the key at the same time; creates the track when needed (with the given
/// interpolation, which is otherwise left as it is).
void setKey(
   Animation& animation,
   int object_id,
   const std::string& target,
   float time,
   const glm::vec3& value,
   Interpolation interpolation
);

/// \brief removes the object's keys at a time (all its keys when time is not given); tracks left without keys go.
/// \return how many keys were removed
int removeKeys(Animation& animation, int object_id, std::optional<float> time);

/// \brief returns the times of the object's keys (all tracks), sorted and without repeats.
std::vector<float> keyTimes(const Animation& animation, int object_id);

/// \brief returns an empty text when the target names an animatable value of the object, else what is wrong.
std::string checkTarget(const Scene& scene, const NodeLibrary& library, int object_id, const std::string& target);
}  // namespace animation

#endif  // ANIMATION_H
