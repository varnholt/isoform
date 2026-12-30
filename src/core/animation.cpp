#include "core/animation.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <glm/common.hpp>

#include "core/scene.h"

namespace
{
constexpr auto position_target = "position";
constexpr auto rotation_target = "rotation";
constexpr auto scale_target = "scale";
constexpr auto turn_target = "turn";
constexpr auto shape_prefix = "shape.";
constexpr auto operation_prefix = "operation.";
constexpr auto modifier_prefix = "modifier.";
constexpr auto pose_prefix = "pose.";
constexpr auto material_prefix = "material.";
constexpr auto light_color_target = "light.color";
constexpr auto mask_part = "mask.";
constexpr auto layer_amount = "amount";

/// \brief the number values of a light that can be keyed besides its colour.
constexpr std::pair<const char*, float Light::*> light_numbers[] = {
   {"light.intensity", &Light::intensity},
   {"light.range", &Light::range},
   {"light.hotspot", &Light::hotspot_degrees},
   {"light.falloff", &Light::falloff_degrees},
   {"light.softness", &Light::softness},
};

/// \brief where an animated value lives: its first number and how many numbers it has (1 to 3).
struct ValueSlot
{
   float* values = nullptr;
   int components = 3;
};

/// \brief reads a whole non-negative number, or nothing.
std::optional<int> indexFrom(std::string_view text)
{
   int value = 0;
   const auto* end = text.data() + text.size();
   const auto [rest, error] = std::from_chars(text.data(), end, value);
   if ((error != std::errc()) || (rest != end) || (value < 0))
   {
      return std::nullopt;
   }
   return value;
}

/// \brief true for the parameter types a track can drive: numbers, 2D and 3D values and switches.
bool animatable(ParameterType type)
{
   return (type == ParameterType::Float) || (type == ParameterType::Vec2) || (type == ParameterType::Vec3) || (type == ParameterType::Bool);
}

/// \brief the slot of a named number, 2D or 3D parameter in a node, or nothing.
std::optional<ValueSlot> parameterValue(NodeInstance& node, std::string_view name, const NodeLibrary& library)
{
   const NodeType* type = library.find(node.type_id);
   if (type == nullptr)
   {
      return std::nullopt;
   }
   for (std::size_t i = 0; i < type->parameters.size(); ++i)
   {
      const ParameterSpec& spec = type->parameters[i];
      if (spec.name != name)
      {
         continue;
      }
      if (!animatable(spec.type))
      {
         return std::nullopt;
      }
      if (node.values.size() < type->parameters.size())
      {
         node.values.resize(type->parameters.size(), glm::vec3(0.0f));
      }
      return ValueSlot{&node.values[i].x, componentCount(spec.type)};
   }
   return std::nullopt;
}

/// \brief the parameter spec behind a node target, for clamping applied values.
const ParameterSpec* parameterSpec(const NodeInstance& node, std::string_view name, const NodeLibrary& library)
{
   const NodeType* type = library.find(node.type_id);
   if (type == nullptr)
   {
      return nullptr;
   }
   const auto found =
      std::find_if(type->parameters.begin(), type->parameters.end(), [&](const ParameterSpec& spec) { return spec.name == name; });
   return (found != type->parameters.end()) ? &*found : nullptr;
}

/// \brief the material layer a "material.<layer>." target names and the rest of the target after it, or nothing.
std::optional<std::pair<MaterialLayer*, std::string_view>> layerTarget(SceneObject& object, std::string_view target)
{
   if (!target.starts_with(material_prefix) || (object.kind != SceneObject::Kind::Shape))
   {
      return std::nullopt;
   }
   const auto rest = target.substr(std::string_view(material_prefix).size());
   const auto dot = rest.find('.');
   const auto index = (dot == std::string_view::npos) ? std::nullopt : indexFrom(rest.substr(0, dot));
   if (!index || (*index >= static_cast<int>(object.material.size())))
   {
      return std::nullopt;
   }
   return std::make_pair(&object.material[static_cast<std::size_t>(*index)], rest.substr(dot + 1));
}

/// \brief the node and parameter name a target names, or nothing for transform, pose, light and layer amount targets.
std::optional<std::pair<NodeInstance*, std::string_view>> nodeTarget(SceneObject& object, std::string_view target)
{
   if (target.starts_with(shape_prefix) && (object.kind == SceneObject::Kind::Shape))
   {
      return std::make_pair(&object.shape, target.substr(std::string_view(shape_prefix).size()));
   }
   if (target.starts_with(operation_prefix))
   {
      return std::make_pair(&object.operation, target.substr(std::string_view(operation_prefix).size()));
   }
   if (target.starts_with(modifier_prefix))
   {
      const auto rest = target.substr(std::string_view(modifier_prefix).size());
      const auto dot = rest.find('.');
      const auto index = (dot == std::string_view::npos) ? std::nullopt : indexFrom(rest.substr(0, dot));
      if (!index || (*index >= static_cast<int>(object.modifiers.size())))
      {
         return std::nullopt;
      }
      return std::make_pair(&object.modifiers[static_cast<std::size_t>(*index)], rest.substr(dot + 1));
   }
   if (const auto layer = layerTarget(object, target))
   {
      auto [material, parameter] = *layer;
      if (parameter.starts_with(mask_part))
      {
         return std::make_pair(&material->mask, parameter.substr(std::string_view(mask_part).size()));
      }
      return std::make_pair(&material->look, parameter);
   }
   return std::nullopt;
}

/// \brief the balls of the object's Skeleton shape, or nullptr.
std::vector<SkeletonBall>* ballsOf(SceneObject& object)
{
   return ((object.kind == SceneObject::Kind::Shape) && !object.shape.balls.empty()) ? &object.shape.balls : nullptr;
}

/// \brief the light number a target names, or nullptr.
float Light::*lightNumber(std::string_view target)
{
   for (const auto& [name, member] : light_numbers)
   {
      if (target == name)
      {
         return member;
      }
   }
   return nullptr;
}

/// \brief where the value a target names lives in an object, or nothing when the object has no such value.
std::optional<ValueSlot> slotOf(SceneObject& object, const std::string& target, const NodeLibrary& library)
{
   if (target == position_target)
   {
      return ValueSlot{&object.transform.position.x};
   }
   if (target == rotation_target)
   {
      return ValueSlot{&object.transform.rotation_degrees.x};
   }
   if (target == scale_target)
   {
      return ValueSlot{&object.transform.scale.x};
   }
   if (target == turn_target)
   {
      return ValueSlot{&object.transform.turn_degrees, 1};
   }
   if (object.kind == SceneObject::Kind::Light)
   {
      if (target == light_color_target)
      {
         return ValueSlot{&object.light.color.x};
      }
      if (const auto member = lightNumber(target))
      {
         return ValueSlot{&(object.light.*member), 1};
      }
      return std::nullopt;
   }
   if (target.starts_with(pose_prefix))
   {
      auto* balls = ballsOf(object);
      const auto index = indexFrom(std::string_view(target).substr(std::string_view(pose_prefix).size()));
      if ((balls == nullptr) || !index || (*index >= static_cast<int>(balls->size())))
      {
         return std::nullopt;
      }
      return ValueSlot{&(*balls)[static_cast<std::size_t>(*index)].rotation_degrees.x};
   }
   if (const auto layer = layerTarget(object, target); layer && (layer->second == layer_amount))
   {
      return ValueSlot{&layer->first->amount, 1};
   }
   if (const auto node = nodeTarget(object, target))
   {
      return parameterValue(*node->first, node->second, library);
   }
   return std::nullopt;
}

float ease(Interpolation interpolation, float fraction)
{
   switch (interpolation)
   {
      case Interpolation::Linear:
         return fraction;
      case Interpolation::Smooth:
         return fraction * fraction * (3.0f - 2.0f * fraction);
      case Interpolation::Step:
         return 0.0f;
   }
   return fraction;
}
}  // namespace

const char* interpolationName(Interpolation interpolation)
{
   switch (interpolation)
   {
      case Interpolation::Linear:
         return "linear";
      case Interpolation::Smooth:
         return "smooth";
      case Interpolation::Step:
         return "step";
   }
   return "smooth";
}

std::optional<Interpolation> interpolationFromName(const std::string& name)
{
   for (const auto interpolation : {Interpolation::Linear, Interpolation::Smooth, Interpolation::Step})
   {
      if (name == interpolationName(interpolation))
      {
         return interpolation;
      }
   }
   return std::nullopt;
}

namespace animation
{
float sceneTime(const Animation& animation, float seconds)
{
   const float duration = std::max(animation.duration, Animation::min_duration);
   if (!animation.loop)
   {
      return std::clamp(seconds, 0.0f, duration);
   }
   const float wrapped = std::fmod(seconds, duration);
   return (wrapped < 0.0f) ? (wrapped + duration) : wrapped;
}

bool moves(const Scene& scene)
{
   return !scene.animation.tracks.empty() || geartrain::hasClock(scene);
}

glm::vec3 evaluate(const AnimationTrack& track, float time)
{
   const auto& keys = track.keys;
   if (keys.empty())
   {
      return glm::vec3(0.0f);
   }
   if (time <= keys.front().time)
   {
      return keys.front().value;
   }
   for (std::size_t i = 1; i < keys.size(); ++i)
   {
      if (time < keys[i].time)
      {
         const AnimationKey& from = keys[i - 1];
         const float span = keys[i].time - from.time;
         const float fraction = (span > 0.0f) ? (time - from.time) / span : 1.0f;
         return glm::mix(from.value, keys[i].value, ease(track.interpolation, fraction));
      }
   }
   return keys.back().value;
}

const AnimationTrack* findTrack(const Animation& animation, int object_id, const std::string& target)
{
   const auto found = std::find_if(
      animation.tracks.begin(),
      animation.tracks.end(),
      [&](const AnimationTrack& track) { return (track.object_id == object_id) && (track.target == target); }
   );
   return (found != animation.tracks.end()) ? &*found : nullptr;
}

std::optional<glm::vec3> targetValue(SceneObject& object, const std::string& target, const NodeLibrary& library, int* components)
{
   const auto slot = slotOf(object, target, library);
   if (!slot)
   {
      return std::nullopt;
   }
   if (components != nullptr)
   {
      *components = slot->components;
   }
   glm::vec3 value(0.0f);
   std::copy_n(slot->values, slot->components, &value.x);
   return value;
}

std::vector<std::string> targetsOf(const SceneObject& object, const NodeLibrary& library)
{
   std::vector<std::string> targets{position_target, rotation_target, scale_target, turn_target};
   if (object.kind == SceneObject::Kind::Light)
   {
      targets.push_back(light_color_target);
      for (const auto& [name, member] : light_numbers)
      {
         targets.push_back(name);
      }
      return targets;
   }
   const auto add_node = [&](const NodeInstance& node, const std::string& prefix)
   {
      const NodeType* type = library.find(node.type_id);
      if (type == nullptr)
      {
         return;
      }
      for (const ParameterSpec& spec : type->parameters)
      {
         if (animatable(spec.type))
         {
            targets.push_back(prefix + spec.name);
         }
      }
   };
   if (object.kind == SceneObject::Kind::Shape)
   {
      add_node(object.shape, shape_prefix);
   }
   add_node(object.operation, operation_prefix);
   for (std::size_t i = 0; i < object.modifiers.size(); ++i)
   {
      add_node(object.modifiers[i], std::string(modifier_prefix) + std::to_string(i) + ".");
   }
   if (object.kind == SceneObject::Kind::Shape)
   {
      for (std::size_t i = 0; i < object.material.size(); ++i)
      {
         const auto layer = std::string(material_prefix) + std::to_string(i) + ".";
         add_node(object.material[i].look, layer);
         if (i > 0)
         {
            // the base layer covers everything, so its amount and mask do nothing
            targets.push_back(layer + layer_amount);
            add_node(object.material[i].mask, layer + mask_part);
         }
      }
   }
   if ((object.kind == SceneObject::Kind::Shape) && !object.shape.balls.empty())
   {
      for (std::size_t i = 0; i < object.shape.balls.size(); ++i)
      {
         targets.push_back(std::string(pose_prefix) + std::to_string(i));
      }
   }
   return targets;
}

void apply(Scene& scene, const NodeLibrary& library, float time)
{
   for (const AnimationTrack& track : scene.animation.tracks)
   {
      SceneObject* object = scene.find(track.object_id);
      if ((object == nullptr) || track.keys.empty())
      {
         continue;
      }
      const auto slot = slotOf(*object, track.target, library);
      if (!slot)
      {
         continue;
      }
      glm::vec3 animated = evaluate(track, time);
      if (const auto node = nodeTarget(*object, track.target))
      {
         if (const ParameterSpec* spec = parameterSpec(*node->first, node->second, library))
         {
            animated = clampToSpec(*spec, animated);
            if (spec->type == ParameterType::Bool)
            {
               // a switch is on from halfway up, the same rule as the exported code
               animated = glm::vec3((animated.x > 0.5f) ? 1.0f : 0.0f, 0.0f, 0.0f);
            }
         }
      }
      std::copy_n(&animated.x, slot->components, slot->values);
      if (object->kind == SceneObject::Kind::Light)
      {
         clampLight(object->light);  // the export clamps the same way
      }
      else if (const auto layer = layerTarget(*object, track.target); layer && (layer->second == layer_amount))
      {
         layer->first->amount = std::clamp(layer->first->amount, 0.0f, 1.0f);
      }
   }
   geartrain::showTime(scene, library, static_cast<double>(scene.animation.time_of_day) + time);
}

void setKey(Animation& animation, int object_id, const std::string& target, float time, const glm::vec3& value, Interpolation interpolation)
{
   auto found = std::find_if(
      animation.tracks.begin(),
      animation.tracks.end(),
      [&](const AnimationTrack& track) { return (track.object_id == object_id) && (track.target == target); }
   );
   if (found == animation.tracks.end())
   {
      animation.tracks.push_back({object_id, target, interpolation, {}});
      found = animation.tracks.end() - 1;
   }
   auto& keys = found->keys;
   const auto same = std::find_if(keys.begin(), keys.end(), [&](const AnimationKey& key) { return std::abs(key.time - time) < same_time; });
   if (same != keys.end())
   {
      same->value = value;
      return;
   }
   keys.push_back({time, value});
   std::sort(keys.begin(), keys.end(), [](const AnimationKey& a, const AnimationKey& b) { return a.time < b.time; });
}

int removeKeys(Animation& animation, int object_id, std::optional<float> time)
{
   int removed = 0;
   for (AnimationTrack& track : animation.tracks)
   {
      if (track.object_id != object_id)
      {
         continue;
      }
      const auto before = track.keys.size();
      std::erase_if(track.keys, [&](const AnimationKey& key) { return !time || (std::abs(key.time - *time) < same_time); });
      removed += static_cast<int>(before - track.keys.size());
   }
   std::erase_if(animation.tracks, [](const AnimationTrack& track) { return track.keys.empty(); });
   return removed;
}

std::vector<float> keyTimes(const Animation& animation, int object_id)
{
   std::vector<float> times;
   for (const AnimationTrack& track : animation.tracks)
   {
      if (track.object_id != object_id)
      {
         continue;
      }
      for (const AnimationKey& key : track.keys)
      {
         times.push_back(key.time);
      }
   }
   std::sort(times.begin(), times.end());
   times.erase(std::unique(times.begin(), times.end(), [](float a, float b) { return std::abs(a - b) < same_time; }), times.end());
   return times;
}

std::string checkTarget(const Scene& scene, const NodeLibrary& library, int object_id, const std::string& target)
{
   const SceneObject* object = scene.find(object_id);
   if ((object == nullptr) || (object_id == 0))
   {
      return "there is no object with id " + std::to_string(object_id);
   }
   if ((target == turn_target) && (object->drive.kind == DriveKind::Clock))
   {
      return "object " + std::to_string(object_id) + " follows the time of day, so its turn cannot be animated";
   }
   if ((target == turn_target) && hasDriver(object->drive))
   {
      return "object " + std::to_string(object_id) + " is turned by object " + std::to_string(object->drive.driver_id) +
             "; animate the turn of the first wheel of the train";
   }
   SceneObject copy = *object;
   copy.children.clear();
   if (!slotOf(copy, target, library))
   {
      return "object " + std::to_string(object_id) + " has no animatable value \"" + target +
             "\" (position, rotation, scale, turn, shape.<parameter>, operation.<parameter>, modifier.<index>.<parameter>, "
             "material.<layer>.<parameter>, material.<layer>.amount, material.<layer>.mask.<parameter>, light.color, "
             "light.intensity, light.range, light.hotspot, light.falloff, light.softness, pose.<ball>)";
   }
   return {};
}
}  // namespace animation
