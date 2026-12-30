#include "core/scenecodebuilder.h"

#include "core/embeddedfiles.h"

#include <glm/gtc/constants.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace scenecode
{

namespace
{
constexpr auto max_shadow_lights = 2;
constexpr auto light_float_stride = 16;  // floats per light in the live parameter buffer
}  // namespace

void collectLights(
   const SceneObject& object,
   const glm::mat4& parent_matrix,
   bool parent_visible,
   std::vector<CollectedLight>& lights,
   std::size_t& skipped,
   std::vector<const SceneObject*>& chain
)
{
   const bool visible = parent_visible && object.visible;
   if (!visible)
   {
      return;
   }
   chain.push_back(&object);
   const glm::mat4 world = parent_matrix * object.transform.toParent();
   if (object.kind == SceneObject::Kind::Light)
   {
      if (lights.size() < static_cast<std::size_t>(Light::max_in_scene))
      {
         CollectedLight collected;
         collected.light = object.light;
         collected.position = glm::vec3(world[3]);
         const auto direction = glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
         if (glm::length(direction) > 0.0f)
         {
            collected.direction = glm::normalize(direction);
         }
         collected.chain = chain;
         lights.push_back(collected);
      }
      else
      {
         ++skipped;
      }
   }
   else
   {
      for (const auto& child : object.children)
      {
         collectLights(child, world, visible, lights, skipped, chain);
      }
   }
   chain.pop_back();
}

CollectedLight sunLight(const Sky& sky)
{
   CollectedLight sun;
   const auto light = sky::sunlight(sky);
   sun.light.type = LightType::Directional;
   sun.light.color = light / std::max(std::max(light.x, light.y), std::max(light.z, 1e-6f));
   // the live view's matte surfaces give back pi/2 times a light's intensity, real ones 1/pi of what falls on them
   sun.light.intensity = std::max(light.x, std::max(light.y, light.z)) * 2.0f * glm::one_over_pi<float>() * glm::one_over_pi<float>();
   sun.light.softness = 1.0f;  // the sun's real size in the sky
   sun.light.cast_shadows = true;
   sun.direction = -sky::toSun(sky);
   return sun;
}

void limitShadowLights(std::vector<CollectedLight>& lights)
{
   int casters = 0;
   for (auto& light : lights)
   {
      light.casts_shadow = light.light.cast_shadows && (casters < max_shadow_lights);
      casters += light.casts_shadow ? 1 : 0;
   }
}

std::string SceneCodeBuilder::lightCode(const std::vector<CollectedLight>& lights)
{
   std::string code =
      "struct SceneLight\n"
      "{\n"
      "   int type;\n"
      "   vec3 position;\n"
      "   vec3 direction;\n"
      "   vec3 color;\n"
      "   float intensity;\n"
      "   float range;\n"
      "   float cos_hotspot;\n"
      "   float cos_falloff;\n"
      "   float softness;\n"
      "   bool cast_shadows;\n"
      "};\n\n";
   code += "const int SCENE_LIGHT_COUNT = " + std::to_string(lights.size()) + ";\n";
   if (_binding == ParameterBinding::Live)
   {
      const auto base = static_cast<int>(_parameters.size());
      for (const auto& light : lights)
      {
         _parameters.push_back(static_cast<float>(static_cast<int>(light.light.type)));
         _parameters.insert(_parameters.end(), {light.position.x, light.position.y, light.position.z});
         _parameters.insert(_parameters.end(), {light.direction.x, light.direction.y, light.direction.z});
         _parameters.insert(_parameters.end(), {light.light.color.x, light.light.color.y, light.light.color.z});
         _parameters.insert(
            _parameters.end(),
            {light.light.intensity,
             light.light.range,
             std::cos(glm::radians(light.light.hotspot_degrees)),
             std::cos(glm::radians(light.light.falloff_degrees)),
             light.light.softness,
             light.casts_shadow ? 1.0f : 0.0f}
         );
      }
      _parameters[1] = static_cast<float>(base);
      const std::string at = "int(P[1]) + i * " + std::to_string(light_float_stride);
      code += "SceneLight sceneLight(int i)\n{\n   int b = " + at +
              ";\n   return SceneLight(int(P[b] + 0.5), vec3(P[b + 1], P[b + 2], P[b + 3]), "
              "vec3(P[b + 4], P[b + 5], P[b + 6]), vec3(P[b + 7], P[b + 8], P[b + 9]), "
              "P[b + 10], P[b + 11], P[b + 12], P[b + 13], P[b + 14], P[b + 15] > 0.0);\n}\n\n";
      return code;
   }
   const auto moving = animateLightsCode(lights);
   code += std::string(moving.empty() ? "const " : "") + "SceneLight SCENE_LIGHTS[" +
           std::to_string(std::max<std::size_t>(lights.size(), 1)) + "] = SceneLight[" +
           std::to_string(std::max<std::size_t>(lights.size(), 1)) + "](\n";
   if (lights.empty())
   {
      code += "   SceneLight(0, vec3(0.0), vec3(0.0, 0.0, -1.0), vec3(1.0), 1.0, 1.0, 0.0, 0.0, 10.0, false)\n";
   }
   for (std::size_t i = 0; i < lights.size(); ++i)
   {
      const auto& light = lights[i];
      const auto type = static_cast<int>(light.light.type);
      const auto c = light.light.color;
      code += "   SceneLight(" + std::to_string(type) + ", " + vec3Literal(light.position) + ", " + vec3Literal(light.direction) + ", " +
              vec3Literal(c) + ", " + floatLiteral(light.light.intensity) + ", " + floatLiteral(light.light.range) + ", " +
              floatLiteral(std::cos(glm::radians(light.light.hotspot_degrees))) + ", " +
              floatLiteral(std::cos(glm::radians(light.light.falloff_degrees))) + ", " + floatLiteral(light.light.softness) + ", " +
              (light.casts_shadow ? "true" : "false") + ")" + ((i + 1 < lights.size()) ? ",\n" : "\n");
   }
   code += ");\n\n";
   code += moving;
   code += "SceneLight sceneLight(int i)\n{\n   return SCENE_LIGHTS[i];\n}\n\n";
   return code;
}

std::vector<std::string> SceneCodeBuilder::sceneVectors(const std::vector<glm::vec3>& values)
{
   std::vector<std::string> code;
   for (const auto& value : values)
   {
      if (_binding != ParameterBinding::Live)
      {
         code.push_back(vec3Literal(value));
         continue;
      }
      // counted from the first light, whose place P[1] holds
      const auto first = "int(P[1]) + " + std::to_string(_parameters.size() - static_cast<std::size_t>(_parameters[1]));
      code.push_back("vec3(P[" + first + "], P[" + first + " + 1], P[" + first + " + 2])");
      _parameters.insert(_parameters.end(), {value.x, value.y, value.z});
   }
   return code;
}

std::string SceneCodeBuilder::skyCode(const Sky& sky)
{
   const auto to_sun = sky::toSun(sky);
   const auto sunlight = sky::sunlight(sky);
   const glm::vec3 weather{sky.brightness, sky.haze, sky.clouds};
   const glm::vec3 cloud_shape{sky.cloud_variation, glm::radians(sky.cloud_direction_degrees), sky.cloud_stretch};
   const glm::vec3 tone{sky.blue, sky.horizon_blue, sky.horizon_clouds};
   const auto values = sceneVectors({to_sun, sunlight, weather, cloud_shape, tone});
   // written code leaves out what the scene does not use, so a Shadertoy builds quickly
   const bool has_horizon_clouds = (_binding == ParameterBinding::Live) || (sky.horizon_clouds > 0.0f);
   return "#define SCENE_HAS_SKY\n" + std::string(has_horizon_clouds ? "#define SKY_HORIZON_CLOUDS\n" : "") +
          "const int SCENE_SUN = 0;  // the sky's sun among the lights\n\n"
          "// the direction towards the sun\n"
          "vec3 skyToSun()\n{\n   return " +
          values[0] +
          ";\n}\n\n"
          "// the sunlight that arrives at the ground\n"
          "vec3 skySunlight()\n{\n   return " +
          values[1] +
          ";\n}\n\n"
          "// brightness, haze, clouds\n"
          "vec3 skyWeather()\n{\n   return " +
          values[2] +
          ";\n}\n\n"
          "// cloud variation, direction (radians) and stretch\n"
          "vec3 skyCloudShape()\n{\n   return " +
          values[3] +
          ";\n}\n\n"
          "// blue, blue at the horizon, clouds at the horizon\n"
          "vec3 skyTone()\n{\n   return " +
          values[4] + ";\n}\n\n" + embeddedText("shaders/sky.glsl") + "\n";
}

std::string SceneCodeBuilder::waterCode(const Water& water)
{
   const auto values = sceneVectors(
      {{water.level, 0.0f, 0.0f},
       {water.wave_height, water.wave_length, glm::radians(water.wave_turn_degrees)},
       water.color,
       {water.clear_depth, water.foam, water.splash}}
   );
   std::string options;
   const bool stretched = water.wave_stretch != 1.0f;
   const bool breaks = water.breaker_height > 0.0f;
   if (stretched || breaks)
   {
      const auto stretch = sceneVectors({{water.wave_stretch, glm::radians(water.stretch_turn_degrees), water.breaker_gaps}});
      options += std::string{stretched ? "#define WATER_IS_STRETCHED\n" : ""} +
                 "// how much longer the waves are along which direction, and how much of a breaking line is missing\n"
                 "vec3 waterStretch()\n{\n   return " +
                 stretch[0] + ";\n}\n\n";
   }
   if (breaks)
   {
      const auto breaker = sceneVectors({{water.breaker_distance, water.breaker_height, static_cast<float>(water.breaker_lines)}});
      options +=
         "#define WATER_BREAKS\n"
         "// distance of the first breaking line from the shore and its height in mm, and how many lines there are\n"
         "vec3 waterBreaker()\n{\n   return " +
         breaker[0] + ";\n}\n\n";
   }
   if (water.deep_depth > 0.0f)
   {
      const auto deep = sceneVectors({water.deep_color, {water.deep_depth, 0.0f, 0.0f}});
      options +=
         "#define WATER_DEEPENS\n"
         "vec3 waterDeepColor()\n{\n   return " +
         deep[0] +
         ";\n}\n\n"
         "// from this depth in mm on only the deep colour is left\n"
         "float waterDeepDepth()\n{\n   return " +
         deep[1] + ".x;\n}\n\n";
   }
   return "#define SCENE_HAS_WATER\n\n"
          "// height of the calm surface, mm\n"
          "float waterLevel()\n{\n   return " +
          values[0] +
          ".x;\n}\n\n"
          "// height and length of the waves in mm, and where they run\n"
          "vec3 waterWaves()\n{\n   return " +
          values[1] +
          ";\n}\n\n"
          "vec3 waterColor()\n{\n   return " +
          values[2] +
          ";\n}\n\n"
          "// how clear it is, how far foam reaches and how far things are wet above the waves, mm\n"
          "vec3 waterReach()\n{\n   return " +
          values[3] + ";\n}\n\n" + options + embeddedText("shaders/water.glsl", _form) + "\n";
}

std::string SceneCodeBuilder::animateLightsCode(const std::vector<CollectedLight>& lights)
{
   if (_animation == nullptr)
   {
      return {};
   }
   std::string body;
   for (std::size_t i = 0; i < lights.size(); ++i)
   {
      const auto& light = lights[i];
      if (light.chain.empty())
      {
         continue;  // the sky's sun stands still
      }
      const auto moves =
         std::any_of(light.chain.begin(), light.chain.end(), [&](const SceneObject* object) { return transformAnimated(*object); });
      const auto light_id = light.chain.back()->id;
      const auto color = trackValue(light_id, "light.color");
      const auto at = "   SCENE_LIGHTS[" + std::to_string(i) + "].";
      if (moves)
      {
         // the world-to-light matrix is the light's own inverse first, then its parents' up to the root
         std::string inverse;
         for (auto object = light.chain.rbegin(); object != light.chain.rend(); ++object)
         {
            const auto& transform = (*object)->transform;
            const auto step = transformAnimated(**object) ? animatedInverse(**object)
                                                          : ("inverseTransform(" + vec3Literal(transform.position) + ", " +
                                                             vec3Literal(transform.rotation_degrees) + ", " + vec3Literal(transform.scale) +
                                                             ", " + floatLiteral(transform.turn_degrees + transform.tick_degrees) + ")");
            inverse += (inverse.empty() ? "" : " * ") + step;
         }
         body += "   {\n      mat4 world = inverse(" + inverse + ");\n";
         body += "   " + at + "position = world[3].xyz;\n";
         body += "   " + at + "direction = normalize((world * vec4(0.0, 0.0, -1.0, 0.0)).xyz);\n   }\n";
      }
      if (color)
      {
         body += at + "color = max(" + *color + ", vec3(0.0));\n";
      }
      body += animateLightNumbersCode(light, at);
   }
   if (body.empty())
   {
      return {};
   }
   _animated_lights = true;
   return "void animateLights()\n{\n" + body + "}\n\n";
}

std::string SceneCodeBuilder::animateLightNumbersCode(const CollectedLight& light, const std::string& at)
{
   // the limits of clampLight(), which the editor applies to the keyed values
   const auto light_id = light.chain.back()->id;
   const auto number = [&](const char* target) { return trackValue(light_id, target); };
   std::string body;
   if (const auto intensity = number("light.intensity"))
   {
      body += at + "intensity = max(" + *intensity + ".x, 0.0);\n";
   }
   if (const auto range = number("light.range"))
   {
      body += at + "range = max(" + *range + ".x, 0.001);\n";
   }
   if (const auto softness = number("light.softness"))
   {
      body += at + "softness = max(" + *softness + ".x, 1.0);\n";
   }
   const auto hotspot = number("light.hotspot");
   const auto falloff = number("light.falloff");
   if (hotspot || falloff)
   {
      const auto hotspot_degrees = hotspot ? (*hotspot + ".x") : floatLiteral(light.light.hotspot_degrees);
      const auto falloff_degrees = falloff ? (*falloff + ".x") : floatLiteral(light.light.falloff_degrees);
      body += "   {\n      float hotspot = clamp(" + hotspot_degrees + ", 0.0, " + floatLiteral(Light::max_hotspot_degrees) + ");\n";
      body += "      float falloff = clamp(" + falloff_degrees + ", hotspot + 0.1, " + floatLiteral(Light::max_falloff_degrees) + ");\n";
      body += "   " + at + "cos_hotspot = cos(radians(hotspot));\n";
      body += "   " + at + "cos_falloff = cos(radians(falloff));\n   }\n";
   }
   return body;
}

std::string SceneCodeBuilder::lampCode(const SceneObject& root)
{
   std::string choices;
   std::string checks;
   const auto visit = [&](const auto& self, const SceneObject& object, const glm::mat4& parent_matrix) -> void
   {
      // modifiers bend a shape away from the points its lamp function knows; such lamps are only found by chance
      if (!object.visible || !object.modifiers.empty())
      {
         return;
      }
      const auto world = parent_matrix * object.transform.toParent();
      for (const auto& child : object.children)
      {
         self(self, child, world);
      }
      if (object.kind != SceneObject::Kind::Shape)
      {
         return;
      }
      const auto* type = _library.find(object.shape.type_id);  // problems with it are reported where the shape is drawn
      if ((type == nullptr) || !type->has_lamp)
      {
         return;
      }
      const auto name = entryFunctionName(*type, "lamp");
      const auto arguments = makeCall(*type, object.shape, object.id, "shape").arguments;
      const auto id = std::to_string(object.id) + ".0";
      const auto scale = std::cbrt(std::abs(glm::determinant(glm::mat3(world))));
      choices += "   {\n      vec3 q = " + transformedPoint(glm::inverse(world), "p") + ";\n      q = " + name + "(q, random, n, a" +
                 arguments + ");\n      if (a > 0.0)\n      {\n         found += 1.0;\n         bool chosen = choice * found < 1.0;\n" +
                 "         choice = chosen ? (choice * found) : ((choice * found - 1.0) / (found - 1.0));\n         if (chosen)\n" +
                 "         {\n            point = " + transformedPoint(world, "q") + ";\n            normal = normalize(" +
                 transformedPoint(world, "(q + n)") + " - point);\n            area = a * " + number(scale * scale) + ";\n         }\n" +
                 "      }\n   }\n";
      checks += "   a = " + entryFunctionName(*type, "lampArea") + "(" + transformedPoint(glm::inverse(world), "p") + ", " +
                transformedPoint(glm::inverse(world), "point") + arguments +
                ");\n   found += (a > 0.0) ? 1.0 : 0.0;\n   area = (id == " + id + ") ? (a * " + number(scale * scale) + ") : area;\n";
   };
   visit(visit, root, glm::mat4(1.0f));
   if (choices.empty())
   {
      return {};
   }
   return "\n#define SCENE_HAS_LAMPS\n"
          "// a random point on a glowing shape, for a surface at p; area is what the point stands for, 0 for no lamp\n"
          "void sceneLamp(vec3 p, vec4 random, float choice, out vec3 point, out vec3 normal, out float area)\n{\n"
          "   point = vec3(0.0);\n   normal = vec3(0.0);\n   area = 0.0;\n   float found = 0.0;\n   vec3 n;\n   float a;\n" +
          choices +
          "   area *= found;\n}\n\n// the area sceneLamp() gives for this point of object id, 0 when it never picks it\n"
          "float sceneLampArea(float id, vec3 p, vec3 point)\n{\n   float area = 0.0;\n   float found = 0.0;\n   float a;\n" +
          checks + "   return area * found;\n}\n";
}

}  // namespace scenecode
