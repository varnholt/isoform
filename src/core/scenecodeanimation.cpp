#include "core/scenecodebuilder.h"

#include "core/skeleton.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace scenecode
{

namespace
{
// a sculpted object's distance: its grid read with the hardware's trilinear filter; outside the grid, the border value
// plus the distance to the grid's box
// Trilinear reads leave the gradient jumping at every cell, which shades a sculpt like sand. Near the surface the
// distance comes from a cubic B-spline instead, built from eight linear reads (Sigg and Hadwiger, GPU Gems 2,
// chapter 20); it blends back to trilinear between 1.5 and 2.5 cells away.
// what the animated code builds its moving parts with (generateAnimatedSceneCode); same order and maths as
// skeleton::rotationMatrix and Transform::toParent
constexpr auto animation_helper_code = R"(mat3 jointRotation(vec3 degrees)
{
   vec3 r = radians(degrees);
   vec3 c = cos(r);
   vec3 s = sin(r);
   mat3 x = mat3(1.0, 0.0, 0.0, 0.0, c.x, s.x, 0.0, -s.x, c.x);
   mat3 y = mat3(c.y, 0.0, -s.y, 0.0, 1.0, 0.0, s.y, 0.0, c.y);
   mat3 z = mat3(c.z, s.z, 0.0, -s.z, c.z, 0.0, 0.0, 0.0, 1.0);
   return z * y * x;
}

mat4 inverseTransform(vec3 position, vec3 degrees, vec3 scale)
{
   mat3 linear = mat3(1.0 / scale.x, 0.0, 0.0, 0.0, 1.0 / scale.y, 0.0, 0.0, 0.0, 1.0 / scale.z) * transpose(jointRotation(degrees));
   return mat4(vec4(linear[0], 0.0), vec4(linear[1], 0.0), vec4(linear[2], 0.0), vec4(-(linear * position), 1.0));
}

)";

// writes one posed skeleton link into the ball list, as skeleton::links stores it; the links hanging from it stay
constexpr auto pose_link_code = R"(void poseLink(int k, vec3 a, float ra, vec3 b, float rb)
{
   point_lists[k] = a.x;
   point_lists[k + 1] = a.y;
   point_lists[k + 2] = a.z;
   point_lists[k + 3] = ra;
   point_lists[k + 4] = b.x;
   point_lists[k + 5] = b.y;
   point_lists[k + 6] = b.z;
   point_lists[k + 7] = rb;
   vec3 centre = 0.5 * (a + b);
   point_lists[k + 8] = centre.x;
   point_lists[k + 9] = centre.y;
   point_lists[k + 10] = centre.z;
   point_lists[k + 11] = 0.5 * length(b - a) + max(ra, rb);
}

)";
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
   return false;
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
      _animation_globals += "mat4 " + name + ";\n";
      _animate_derived += "   " + name + " = inverseTransform(" + position + ", " + rotation + ", " + scale + ");\n";
   }
   return name;
}

void SceneCodeBuilder::animatePose(const std::vector<SkeletonBall>& balls, int object_id, std::size_t first)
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
      code += "      poseLink(" + std::to_string(first + 1 + values_per_link * k) + ", p" + a + ", " +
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
   std::string code = animation_helper_code;
   if (_animated_point_lists)
   {
      code += pose_link_code;
   }
   code += _animation_functions + _animation_globals + "\n";
   // the lights are declared later, so animateScene() reaches them through a prototype
   code += _animated_lights ? "void animateLights();\n\n" : "";
   code +=
      "void animateScene(float t)\n{\n" + _animate_tracks + _animate_derived + (_animated_lights ? "   animateLights();\n" : "") + "}\n\n";
   return code;
}

}  // namespace scenecode
