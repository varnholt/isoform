#include "core/scenecodebuilder.h"

#include "core/embeddedfiles.h"
#include "core/skeleton.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace scenecode
{

namespace
{

}  // namespace

std::string SceneCodeBuilder::animatedParameter(const ParameterSpec& spec, const std::string& value)
{
   std::string expression = value;
   if (spec.type == ParameterType::Float)
   {
      expression += ".x";
   }
   else if (spec.type == ParameterType::Vec2)
   {
      expression += ".xy";
   }
   if (spec.type == ParameterType::Bool)
   {
      return "int(" + value + ".x > 0.5)";  // the editor's rule too (animation::apply)
   }
   return (spec.unit == ParameterUnit::Angle) ? ("radians(" + expression + ")") : expression;
}

std::optional<std::string> SceneCodeBuilder::trackValue(int object_id, const std::string& target)
{
   if (_animation == nullptr)
   {
      return std::nullopt;
   }
   if (target == "shape.wind")
   {
      if (const auto wound = windValue(object_id))
      {
         return wound;
      }
   }
   const auto found = _track_of.find({object_id, target});
   if (found == _track_of.end())
   {
      return std::nullopt;
   }
   const auto name = "anim_" + std::to_string(found->second);
   if (_declared_tracks.insert(found->second).second)
   {
      const AnimationTrack& track = _animation->tracks[found->second];
      std::string function = "// object " + std::to_string(object_id) + ", " + track.target + "\nvec3 track_" +
                             std::to_string(found->second) + "(float t)\n{\n";
      const auto& keys = track.keys;
      function += "   if (t <= " + floatLiteral(keys.front().time) + ") return " + vec3Literal(keys.front().value) + ";\n";
      for (std::size_t i = 1; i < keys.size(); ++i)
      {
         const auto& from = keys[i - 1];
         const auto& to = keys[i];
         std::string value;
         const auto fraction = "(t - " + floatLiteral(from.time) + ") / " + floatLiteral(std::max(to.time - from.time, 1e-6f));
         switch (track.interpolation)
         {
            case Interpolation::Step:
               value = vec3Literal(from.value);
               break;
            case Interpolation::Linear:
               value = "mix(" + vec3Literal(from.value) + ", " + vec3Literal(to.value) + ", " + fraction + ")";
               break;
            case Interpolation::Smooth:
               value = "mix(" + vec3Literal(from.value) + ", " + vec3Literal(to.value) + ", smoothstep(0.0, 1.0, " + fraction + "))";
               break;
         }
         function += "   if (t < " + floatLiteral(to.time) + ") return " + value + ";\n";
      }
      function += "   return " + vec3Literal(keys.back().value) + ";\n}\n\n";
      _animation_functions += function;
      _animation_globals += "vec3 " + name + ";\n";
      _animate_tracks += "   " + name + " = track_" + std::to_string(found->second) + "(t);\n";
   }
   return name;
}

bool SceneCodeBuilder::transformAnimated(const SceneObject& object) const
{
   if (_animation == nullptr)
   {
      return false;
   }
   for (const auto* target : {"position", "rotation", "scale"})
   {
      if (_track_of.count({object.id, target}) != 0)
      {
         return true;
      }
   }
   return animatedTurn(object).has_value();
}

std::optional<geartrain::TurnLaw> SceneCodeBuilder::animatedTurn(const SceneObject& object) const
{
   if (geartrain::isWound(object, _library))
   {
      return std::nullopt;  // it is wound instead, see windValue
   }
   return runningLaw(object);
}

std::optional<geartrain::TurnLaw> SceneCodeBuilder::runningLaw(const SceneObject& object) const
{
   const auto law = geartrain::turnOf(*_scene, _library, object.id);
   const SceneObject* first = _scene->find(law.root_id);
   const bool runs = _track_of.contains({law.root_id, "turn"}) || ((first != nullptr) && (first->drive.kind == DriveKind::Clock));
   return runs ? std::optional(law) : std::nullopt;
}

std::string SceneCodeBuilder::turnCode(const geartrain::TurnLaw& law)
{
   std::string first = firstTurn(law.root_id);
   std::string swing;
   if (const auto ticking = geartrain::tickingOf(*_scene, _library, law.root_id))
   {
      _ticks = true;
      const std::string arguments = "(" + first + ", " + floatLiteral(static_cast<float>(ticking->tick_degrees)) + ", ";
      first = "escapementTurn" + arguments + floatLiteral(static_cast<float>(escapement::jump(*ticking))) + ")";
      if (law.swing_degrees != 0.0)
      {
         swing = " + " + floatLiteral(static_cast<float>(law.swing_degrees)) + " * escapementSwing" + arguments +
                 (law.snaps ? "true)" : "false)");
      }
   }
   return floatLiteral(static_cast<float>(law.offset_degrees)) + " + " + floatLiteral(static_cast<float>(law.ratio)) + " * " + first +
          swing;
}

std::optional<std::string> SceneCodeBuilder::windValue(int object_id)
{
   const SceneObject* object = _scene->find(object_id);
   const auto law = ((object != nullptr) && geartrain::isWound(*object, _library)) ? runningLaw(*object) : std::nullopt;
   if (!law)
   {
      return std::nullopt;
   }
   const auto name = "anim_wind_" + std::to_string(object_id);
   if (_animation_globals.find(name + ";") == std::string::npos)
   {
      _animation_globals += "vec3 " + name + ";\n";
      _animate_derived += "   " + name + " = vec3(" + turnCode(*law) + ", 0.0, 0.0);\n";
   }
   return name;
}

std::string SceneCodeBuilder::firstTurn(int object_id)
{
   const Drive& drive = _scene->find(object_id)->drive;
   if (drive.kind != DriveKind::Clock)
   {
      return *trackValue(object_id, "turn") + ".x";
   }
   _follows_clock = true;
   const float period = drive.flipped ? -drive.period_seconds : drive.period_seconds;
   return "clockTurn(" + floatLiteral(period) + ", " + floatLiteral(drive.ticks_per_second) + ")";
}

std::string SceneCodeBuilder::animatedInverse(const SceneObject& object)
{
   const auto name = "anim_inverse_" + std::to_string(object.id);
   if (_declared_matrices.insert(object.id).second)
   {
      const auto& transform = object.transform;
      const auto position = trackValue(object.id, "position").value_or(vec3Literal(transform.position));
      const auto rotation = trackValue(object.id, "rotation").value_or(vec3Literal(transform.rotation_degrees));
      const auto scale = trackValue(object.id, "scale").value_or(vec3Literal(transform.scale));
      auto turn = floatLiteral(transform.turn_degrees + transform.tick_degrees);
      if (const auto law = animatedTurn(object))
      {
         turn = turnCode(*law);
      }
      _animation_globals += "mat4 " + name + ";\n";
      _animate_derived += "   " + name + " = inverseTransform(" + position + ", " + rotation + ", " + scale + ", " + turn + ");\n";
   }
   return name;
}

void SceneCodeBuilder::animatePose(const std::vector<SkeletonBall>& balls, int object_id, std::size_t first, std::size_t stride)
{
   if (_animation == nullptr)
   {
      return;
   }
   std::vector<std::optional<std::string>> rotations;
   auto any = false;
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      rotations.push_back(trackValue(object_id, "pose." + std::to_string(i)));
      any = any || rotations.back().has_value();
   }
   if (!any)
   {
      return;
   }
   _animated_point_lists = true;
   std::string code = "   // pose of object " + std::to_string(object_id) + "\n   {\n";
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      const auto index = std::to_string(i);
      const SkeletonBall& ball = balls[i];
      const auto turned = rotations[i] || (ball.rotation_degrees != glm::vec3(0.0f));
      const auto joint = turned ? ("jointRotation(" + rotations[i].value_or(vec3Literal(ball.rotation_degrees)) + ")") : std::string();
      const int parent = ball.parent;
      if ((parent < 0) || (parent >= static_cast<int>(i)))
      {
         code += "      mat3 m" + index + " = " + (turned ? joint : std::string("mat3(1.0)")) + ";\n";
         code += "      vec3 p" + index + " = " + vec3Literal(ball.position) + ";\n";
         continue;
      }
      const auto above = std::to_string(parent);
      code += "      mat3 m" + index + " = m" + above + (turned ? (" * " + joint) : std::string()) + ";\n";
      code += "      vec3 p" + index + " = p" + above + " + m" + above + " * " +
              vec3Literal(ball.position - balls[static_cast<std::size_t>(parent)].position) + ";\n";
   }
   const auto pairs = skeleton::linkBalls(balls);
   for (std::size_t k = 0; k < pairs.size(); ++k)
   {
      const auto a = std::to_string(pairs[k].first);
      const auto b = std::to_string(pairs[k].second);
      code += "      poseLink(" + std::to_string(first + 1 + stride * k) + ", p" + a + ", " +
              floatLiteral(balls[static_cast<std::size_t>(pairs[k].first)].radius) + ", p" + b + ", " +
              floatLiteral(balls[static_cast<std::size_t>(pairs[k].second)].radius) + ");\n";
   }
   _animate_derived += code + "   }\n";
}

std::string SceneCodeBuilder::animationCode() const
{
   if (_animation == nullptr)
   {
      return {};
   }
   // what the animated code builds its moving parts with; same order and maths as skeleton::rotationMatrix and
   // Transform::toParent
   std::string code = embeddedText("shaders/animationhelpers.glsl");
   if (_follows_clock)
   {
      code += embeddedText("shaders/clock.glsl");
   }
   if (_ticks)
   {
      code += embeddedText("shaders/escapement.glsl");
   }
   if (_animated_point_lists)
   {
      // writes one posed skeleton link into the ball list, as skeleton::links stores it
      code += embeddedText("shaders/poselink.glsl");
   }
   code += _animation_functions + _animation_globals + "\n";
   // the lights are declared later, so animateScene() reaches them through a prototype
   code += _animated_lights ? "void animateLights();\n\n" : "";
   code +=
      "void animateScene(float t)\n{\n" + _animate_tracks + _animate_derived + (_animated_lights ? "   animateLights();\n" : "") + "}\n\n";
   return code;
}

}  // namespace scenecode
