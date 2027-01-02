#include "core/scenejson.h"
#include "core/colortext.h"
#include "core/outlinecurve.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "core/sculptmask.h"
#include "core/sculptpaint.h"
#include "core/voxelcodec.h"

namespace
{
constexpr auto format_name = "isoform-scene";
constexpr auto format_version = 2;
constexpr auto format_version_without_sculpts = 1;  // older programs can still read these scenes
constexpr auto same_as = "same_as";                 // in place of a sculpt's data: the id of the object that has it
constexpr auto json_indent = 2;
constexpr auto vec3_components = 3;

constexpr auto kind_shape = "shape";
constexpr auto kind_group = "group";
constexpr auto kind_light = "light";
constexpr auto kind_volume = "volume";
// a sculpted volume's compressed distances may be larger than an image; this keeps a broken file from asking for more
constexpr std::size_t max_volume_bytes = std::size_t{256} * 1024 * 1024;

using json = nlohmann::json;

constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encodeImage(const std::string& bytes)
{
   std::string result;
   result.reserve((bytes.size() + 2) / 3 * 4);
   unsigned bits = 0;
   int count = 0;
   for (unsigned char byte : bytes)
   {
      bits = (bits << 8) | byte;
      count += 8;
      while (count >= 6)
      {
         count -= 6;
         result += alphabet[(bits >> count) & 63];
      }
   }
   if (count)
   {
      result += alphabet[(bits << (6 - count)) & 63];
   }
   while (result.size() % 4)
   {
      result += '=';
   }
   return result;
}

std::shared_ptr<const std::string> decodeImage(const std::string& data, std::size_t max_bytes = ImageReference::max_bytes)
{
   if (data.empty() || data.size() % 4 || data.size() > (max_bytes + 2) / 3 * 4)
   {
      return {};
   }
   const auto padding = data.ends_with("==") ? 2u : data.ends_with("=") ? 1u : 0u;
   const auto size = data.size() / 4 * 3 - padding;
   if (size > max_bytes)
   {
      return {};
   }
   auto result = std::make_shared<std::string>();
   result->reserve(size);
   unsigned bits = 0;
   int count = 0;
   for (std::size_t i = 0; i < data.size() - padding; ++i)
   {
      const auto digit = alphabet.find(data[i]);
      if (digit == std::string_view::npos)
      {
         return {};
      }
      bits = (bits << 6) | static_cast<unsigned>(digit);
      count += 6;
      if (count >= 8)
      {
         count -= 8;
         result->push_back(static_cast<char>((bits >> count) & 255));
      }
   }
   return result;
}

json vectorToJson(const glm::vec3& value)
{
   return json::array({value.x, value.y, value.z});
}

glm::vec3 vectorFromJson(const json& value, const glm::vec3& fallback)
{
   if (!value.is_array())
   {
      return fallback;
   }
   auto result = fallback;
   for (auto i = 0; (i < vec3_components) && (i < static_cast<int>(value.size())); ++i)
   {
      if (value[i].is_number())
      {
         result[i] = value[i].get<float>();
      }
   }
   return result;
}

json pointsToJson(const std::vector<glm::vec3>& points)
{
   auto list = json::array();
   for (const auto& point : points)
   {
      list.push_back(vectorToJson(point));
   }
   return list;
}

/// a skeleton's balls, each [x, y, z, radius, parent], plus the pose rotation [..., rx, ry, rz] when the ball is turned
json ballsToJson(const std::vector<SkeletonBall>& balls)
{
   auto list = json::array();
   for (const auto& ball : balls)
   {
      json entry = {ball.position.x, ball.position.y, ball.position.z, ball.radius, ball.parent};
      if (ball.rotation_degrees != glm::vec3(0.0f))
      {
         entry.insert(entry.end(), {ball.rotation_degrees.x, ball.rotation_degrees.y, ball.rotation_degrees.z});
      }
      list.push_back(entry);
   }
   return list;
}

/// a list of [x, y, z, radius, parent] or [x, y, z, radius, parent, rx, ry, rz] entries; others are left out
std::vector<SkeletonBall> ballsFromJson(const json& value)
{
   constexpr std::size_t ball_numbers = 5;
   constexpr std::size_t posed_ball_numbers = 8;
   std::vector<SkeletonBall> balls;
   if (!value.is_array())
   {
      return balls;
   }
   for (const auto& entry : value)
   {
      if (!entry.is_array() || ((entry.size() != ball_numbers) && (entry.size() != posed_ball_numbers)) ||
          !std::all_of(entry.begin(), entry.end(), [](const json& number) { return number.is_number(); }))
      {
         continue;
      }
      SkeletonBall ball{
         {entry[0].get<float>(), entry[1].get<float>(), entry[2].get<float>()},
         entry[3].get<float>(),
         static_cast<int>(std::lround(entry[4].get<double>()))
      };
      if (entry.size() == posed_ball_numbers)
      {
         ball.rotation_degrees = {entry[5].get<float>(), entry[6].get<float>(), entry[7].get<float>()};
      }
      balls.push_back(ball);
   }
   return balls;
}

/// the keyframes: duration, loop and per track the object, target, interpolation and [time, x, y, z] keys; tracks of
/// objects that are gone are left out
json cameraKeyToJson(const CameraKey& key)
{
   const auto& camera = key.camera;
   json result{
      {"time", key.time},
      {"eye", vectorToJson(camera.eye)},
      {"target", vectorToJson(camera.target)},
      {"angle", camera.horizontal_degrees},
      {"roll", camera.roll_degrees},
      {"lens_radius", camera.lens_radius_mm},
      {"focus", camera.focus_mm}
   };
   if (key.cut)
   {
      result["cut"] = true;
   }
   if (key.smooth)
   {
      result["smooth"] = true;
   }
   return result;
}

CameraKey cameraKeyFromJson(const json& value)
{
   CameraKey key;
   auto& camera = key.camera;
   key.time = value.at("time").get<float>();
   camera.eye = vectorFromJson(value.at("eye"), camera.eye);
   camera.target = vectorFromJson(value.at("target"), camera.target);
   camera.horizontal_degrees = std::clamp(value.value("angle", camera.horizontal_degrees), 1.0f, 170.0f);
   camera.roll_degrees = value.value("roll", camera.roll_degrees);
   camera.lens_radius_mm = std::max(value.value("lens_radius", camera.lens_radius_mm), 0.0f);
   camera.focus_mm = std::max(value.value("focus", camera.focus_mm), 0.0f);
   key.cut = value.value("cut", false);
   key.smooth = value.value("smooth", false);
   return key;
}

json pictureToJson(const PictureLook& look)
{
   auto flares = json::array();
   for (const auto& flare : look.flares)
   {
      flares.push_back(
         {{"position", vectorToJson(flare.position)},
          {"color", vectorToJson(flare.color)},
          {"strength", flare.strength},
          {"direction", vectorToJson(flare.direction)}}
      );
   }
   json result{
      {"exposure", look.exposure},
      {"vignette", look.vignette},
      {"haze_color", vectorToJson(look.haze_color)},
      {"haze_per_meter", look.haze_per_meter},
      {"shutter", look.shutter},
      {"flares", flares}
   };
   if (look.denoise)
   {
      result["denoise"] = true;
   }
   if (look.sky != Sky{})
   {
      result["sky"] = {
         {"enabled", look.sky.enabled},
         {"sun_turn", look.sky.sun_turn_degrees},
         {"sun_height", look.sky.sun_height_degrees},
         {"brightness", look.sky.brightness},
         {"haze", look.sky.haze},
         {"clouds", look.sky.clouds},
         {"cloud_variation", look.sky.cloud_variation},
         {"cloud_direction", look.sky.cloud_direction_degrees},
         {"cloud_stretch", look.sky.cloud_stretch},
         {"horizon_clouds", look.sky.horizon_clouds},
         {"blue", look.sky.blue},
         {"horizon_blue", look.sky.horizon_blue}
      };
   }
   if (look.water != Water{})
   {
      result["water"] = {
         {"enabled", look.water.enabled},
         {"level", look.water.level},
         {"wave_height", look.water.wave_height},
         {"wave_length", look.water.wave_length},
         {"wave_turn", look.water.wave_turn_degrees},
         {"color", vectorToJson(look.water.color)},
         {"clear_depth", look.water.clear_depth},
         {"foam", look.water.foam},
         {"splash", look.water.splash},
         {"wave_stretch", look.water.wave_stretch},
         {"stretch_turn", look.water.stretch_turn_degrees},
         {"breaker_height", look.water.breaker_height},
         {"breaker_distance", look.water.breaker_distance},
         {"breaker_gaps", look.water.breaker_gaps},
         {"breaker_lines", look.water.breaker_lines},
         {"deep_color", vectorToJson(look.water.deep_color)},
         {"deep_depth", look.water.deep_depth}
      };
   }
   return result;
}

PictureLook pictureFromJson(const json& value)
{
   PictureLook look;
   look.exposure = std::max(value.value("exposure", look.exposure), 0.0f);
   look.vignette = std::clamp(value.value("vignette", look.vignette), 0.0f, 0.5f);
   look.haze_color = colortext::colorFromJson(value.value("haze_color", json::array()), look.haze_color).value_or(look.haze_color);
   look.haze_per_meter = std::max(value.value("haze_per_meter", look.haze_per_meter), 0.0f);
   look.shutter = std::max(value.value("shutter", look.shutter), 0.0f);
   for (const auto& item : value.value("flares", json::array()))
   {
      LensFlare flare;
      flare.position = vectorFromJson(item.at("position"), flare.position);
      flare.color = colortext::colorFromJson(item.value("color", json::array()), flare.color).value_or(flare.color);
      flare.strength = item.value("strength", flare.strength);
      flare.direction = vectorFromJson(item.value("direction", json::array()), flare.direction);
      look.flares.push_back(flare);
   }
   look.denoise = value.value("denoise", look.denoise);
   if (const auto found = value.find("sky"); (found != value.end()) && found->is_object())
   {
      look.sky.enabled = found->value("enabled", true);
      look.sky.sun_turn_degrees = found->value("sun_turn", look.sky.sun_turn_degrees);
      look.sky.sun_height_degrees = found->value("sun_height", look.sky.sun_height_degrees);
      look.sky.brightness = found->value("brightness", look.sky.brightness);
      look.sky.haze = found->value("haze", look.sky.haze);
      look.sky.clouds = found->value("clouds", look.sky.clouds);
      look.sky.cloud_variation = found->value("cloud_variation", look.sky.cloud_variation);
      look.sky.cloud_direction_degrees = found->value("cloud_direction", look.sky.cloud_direction_degrees);
      look.sky.cloud_stretch = found->value("cloud_stretch", look.sky.cloud_stretch);
      look.sky.horizon_clouds = found->value("horizon_clouds", look.sky.horizon_clouds);
      look.sky.blue = found->value("blue", look.sky.blue);
      look.sky.horizon_blue = found->value("horizon_blue", look.sky.horizon_blue);
      sky::clamp(look.sky);
   }
   if (const auto found = value.find("water"); (found != value.end()) && found->is_object())
   {
      look.water.enabled = found->value("enabled", true);
      look.water.level = found->value("level", look.water.level);
      look.water.wave_height = found->value("wave_height", look.water.wave_height);
      look.water.wave_length = found->value("wave_length", look.water.wave_length);
      look.water.wave_turn_degrees = found->value("wave_turn", look.water.wave_turn_degrees);
      look.water.color = vectorFromJson(found->value("color", json::array()), look.water.color);
      look.water.clear_depth = found->value("clear_depth", look.water.clear_depth);
      look.water.foam = found->value("foam", look.water.foam);
      look.water.splash = found->value("splash", look.water.splash);
      look.water.wave_stretch = found->value("wave_stretch", look.water.wave_stretch);
      look.water.stretch_turn_degrees = found->value("stretch_turn", look.water.stretch_turn_degrees);
      look.water.breaker_height = found->value("breaker_height", look.water.breaker_height);
      look.water.breaker_distance = found->value("breaker_distance", look.water.breaker_distance);
      look.water.breaker_gaps = found->value("breaker_gaps", look.water.breaker_gaps);
      look.water.breaker_lines = found->value("breaker_lines", look.water.breaker_lines);
      look.water.deep_color = vectorFromJson(found->value("deep_color", json::array()), look.water.deep_color);
      look.water.deep_depth = found->value("deep_depth", look.water.deep_depth);
      water::clamp(look.water);
   }
   return look;
}

json animationToJson(const Scene& scene)
{
   const Animation& animation = scene.animation;
   auto tracks = json::array();
   for (const auto& track : animation.tracks)
   {
      if ((scene.find(track.object_id) == nullptr) || track.keys.empty())
      {
         continue;
      }
      auto keys = json::array();
      for (const auto& key : track.keys)
      {
         keys.push_back({key.time, key.value.x, key.value.y, key.value.z});
      }
      tracks.push_back(
         {{"object", track.object_id}, {"target", track.target}, {"interpolation", interpolationName(track.interpolation)}, {"keys", keys}}
      );
   }
   json result{{"duration", animation.duration}, {"loop", animation.loop}, {"tracks", tracks}};
   if (animation.time_of_day != Animation{}.time_of_day)
   {
      result["time_of_day"] = animation.time_of_day;
   }
   if (!animation.camera.empty())
   {
      auto camera = json::array();
      for (const auto& key : animation.camera)
      {
         camera.push_back(cameraKeyToJson(key));
      }
      result["camera"] = camera;
   }
   return result;
}

bool animationFromJson(const json& value, Animation& animation, std::string& error)
{
   animation.duration = std::max(value.value("duration", animation.duration), Animation::min_duration);
   animation.loop = value.value("loop", animation.loop);
   animation.time_of_day = value.value("time_of_day", animation.time_of_day);
   for (const auto& item : value.value("camera", json::array()))
   {
      animation.camera.push_back(cameraKeyFromJson(item));
   }
   std::ranges::stable_sort(animation.camera, {}, &CameraKey::time);
   const auto tracks = value.find("tracks");
   if (tracks == value.end())
   {
      return true;
   }
   if (!tracks->is_array())
   {
      error = "expected an array of animation tracks";
      return false;
   }
   for (const auto& item : *tracks)
   {
      AnimationTrack track;
      track.object_id = item.at("object").get<int>();
      track.target = item.at("target").get<std::string>();
      track.interpolation = interpolationFromName(item.value("interpolation", std::string("smooth"))).value_or(Interpolation::Smooth);
      for (const auto& key : item.at("keys"))
      {
         if (!key.is_array() || (key.size() != 4) || !std::all_of(key.begin(), key.end(), [](const json& n) { return n.is_number(); }))
         {
            error = "an animation key must be [time, x, y, z]";
            return false;
         }
         track.keys.push_back({key[0].get<float>(), {key[1].get<float>(), key[2].get<float>(), key[3].get<float>()}});
      }
      std::sort(track.keys.begin(), track.keys.end(), [](const AnimationKey& a, const AnimationKey& b) { return a.time < b.time; });
      if (!track.keys.empty())
      {
         animation.tracks.push_back(std::move(track));
      }
   }
   return true;
}

/// a list of [x, y] or [x, y, rounding] entries; anything else gives an empty list
std::vector<glm::vec3> pointsFromJson(const json& value)
{
   std::vector<glm::vec3> points;
   if (!value.is_array())
   {
      return points;
   }
   for (const auto& entry : value)
   {
      points.push_back(vectorFromJson(entry, glm::vec3(0.0f)));
   }
   return points;
}

json parameterToJson(const ParameterSpec& spec, const glm::vec3& value)
{
   switch (spec.type)
   {
      case ParameterType::Float:
         return value.x;
      case ParameterType::Vec2:
         return json::array({value.x, value.y});
      case ParameterType::Vec3:
         return vectorToJson(value);
      case ParameterType::Bool:
         return value.x != 0.0f;
      case ParameterType::Points:
      case ParameterType::Balls:
      case ParameterType::Text:
         break;  // written from NodeInstance::points, balls and text by the caller
   }
   return value.x;
}

/// accepts a number, a bool or an array, so hand-edited files and changed parameter types still load
glm::vec3 parameterFromJson(const json& value, const glm::vec3& fallback)
{
   if (value.is_boolean())
   {
      return glm::vec3(value.get<bool>() ? 1.0f : 0.0f, 0.0f, 0.0f);
   }
   if (value.is_number())
   {
      return glm::vec3(value.get<float>(), 0.0f, 0.0f);
   }
   return vectorFromJson(value, fallback);
}

// heights to a hundredth of a millimetre; null where there is no ground
json groundToJson(const HeightGrid& ground)
{
   constexpr double steps_per_mm = 100.0;
   json heights = json::array();
   for (int row = 0; row < ground.rows; ++row)
   {
      for (int column = 0; column < ground.columns; ++column)
      {
         const double height = std::round(static_cast<double>(ground.at(column, row)) * steps_per_mm) / steps_per_mm;
         heights.push_back(ground.isGround(column, row) ? json(height) : json());
      }
   }
   return {
      {"columns", ground.columns},
      {"rows", ground.rows},
      {"origin", {ground.origin.x, ground.origin.y}},
      {"spacing", {ground.spacing.x, ground.spacing.y}},
      {"heights", heights}
   };
}

// a ground whose numbers do not fit together is left out
HeightGrid groundFromJson(const json& value)
{
   const auto pair = [&](const char* name, glm::vec2 standard)
   {
      const auto found = value.find(name);
      const bool usable =
         (found != value.end()) && found->is_array() && (found->size() == 2) && (*found)[0].is_number() && (*found)[1].is_number();
      return usable ? glm::vec2((*found)[0].get<float>(), (*found)[1].get<float>()) : standard;
   };
   const auto count = [&](const char* name)
   {
      const auto found = value.find(name);
      return ((found != value.end()) && found->is_number_integer()) ? found->get<int>() : 0;
   };
   HeightGrid ground;
   ground.columns = count("columns");
   ground.rows = count("rows");
   ground.origin = pair("origin", ground.origin);
   ground.spacing = pair("spacing", ground.spacing);
   if (const auto heights = value.find("heights"); (heights != value.end()) && heights->is_array())
   {
      for (const auto& height : *heights)
      {
         ground.heights.push_back(height.is_number() ? height.get<float>() : HeightGrid::no_ground);
      }
   }
   return ground.isValid() ? ground : HeightGrid{};
}

std::vector<SurfacePartFix> partFixesFromJson(const json& value)
{
   std::vector<SurfacePartFix> fixes;
   if (!value.is_array())
   {
      return fixes;
   }
   for (const auto& entry : value)
   {
      if (!entry.is_object())
      {
         continue;
      }
      SurfacePartFix fix;
      fix.part = std::max(entry.value("part", 0), 0);
      fix.from_other_end = entry.value("from_other_end", false);
      fix.reversed = entry.value("reversed", false);
      fix.seam_turn_degrees = entry.value("seam_turn_degrees", 0.0f);
      fixes.push_back(fix);
   }
   return fixes;
}

json nodeToJson(const NodeInstance& node, const NodeLibrary& library)
{
   json result;
   result["type"] = node.type_id;
   result["enabled"] = node.enabled;

   const auto* type = library.find(node.type_id);
   if (type == nullptr)
   {
      // without the type there are no names; keep the raw values so a later load with the type restores them
      auto values = json::array();
      for (const auto& value : node.values)
      {
         values.push_back(vectorToJson(value));
      }
      result["values_by_index"] = values;
      return result;
   }

   auto values = json::object();
   for (auto i = 0u; (i < type->parameters.size()) && (i < node.values.size()); ++i)
   {
      const auto& spec = type->parameters[i];
      if (spec.type == ParameterType::Balls)
      {
         values[spec.name] = ballsToJson(node.balls);
         continue;
      }
      if (spec.type == ParameterType::Text)
      {
         values[spec.name] = node.text;
         continue;
      }
      values[spec.name] = (spec.type == ParameterType::Points) ? pointsToJson(node.points) : parameterToJson(spec, node.values[i]);
   }
   for (std::size_t i = 0; i < node.points.size(); ++i)
   {
      if (node.points[i].z == outlinecurve::handle)
      {
         result["bezier_handles"].push_back(i);
      }
   }
   result["values"] = values;
   if (!node.part_fixes.empty())
   {
      result["part_fixes"] = partFixesToJson(node.part_fixes);
   }
   if (node.ground.columns > 0)
   {
      result["ground"] = groundToJson(node.ground);
   }
   if (!node.pattern.empty())
   {
      result["pattern"] = nodeToJson(node.pattern.front(), library);
   }
   return result;
}

NodeInstance nodeFromJson(const json& data, const NodeLibrary& library)
{
   NodeInstance node;
   node.type_id = data.value("type", std::string());
   node.enabled = data.value("enabled", true);

   std::vector<glm::vec3> by_index;
   if (const auto found = data.find("values_by_index"); (found != data.end()) && found->is_array())
   {
      for (const auto& value : *found)
      {
         by_index.push_back(parameterFromJson(value, glm::vec3(0.0f)));
      }
   }
   const auto named = data.find("values");
   const auto has_named = (named != data.end()) && named->is_object();

   const auto* type = library.find(node.type_id);
   if (type == nullptr)
   {
      node.values = by_index;
      if (has_named)
      {
         // the order of named values is unknown without the type; keep them rather than drop them
         for (const auto& [name, value] : named->items())
         {
            node.values.push_back(parameterFromJson(value, glm::vec3(0.0f)));
         }
      }
      return node;
   }

   for (auto i = 0u; i < type->parameters.size(); ++i)
   {
      const auto& spec = type->parameters[i];
      if (spec.type == ParameterType::Balls)
      {
         const auto found = has_named ? named->find(spec.name) : named;
         const auto balls = (has_named && (found != named->end())) ? ballsFromJson(*found) : spec.default_balls;
         node.balls = skeleton::clampBalls(balls, spec.default_balls);
         node.values.emplace_back(0.0f);
         continue;
      }
      if (spec.type == ParameterType::Text)
      {
         const auto found = has_named ? named->find(spec.name) : named;
         node.text = (has_named && (found != named->end()) && found->is_string()) ? found->get<std::string>() : spec.default_text;
         node.values.emplace_back(0.0f);
         continue;
      }
      if (spec.type == ParameterType::Points)
      {
         const auto found = has_named ? named->find(spec.name) : named;
         node.points = clampPoints(spec, (has_named && (found != named->end())) ? pointsFromJson(*found) : spec.default_points);
         if (data.contains("bezier_handles") && data["bezier_handles"].is_array())
         {
            for (const auto& entry : data["bezier_handles"])
            {
               if (entry.is_number_integer() && entry.get<std::size_t>() < node.points.size())
               {
                  node.points[entry.get<std::size_t>()].z = outlinecurve::handle;
               }
            }
         }
         node.values.emplace_back(0.0f);
         continue;
      }
      auto value = (i < by_index.size()) ? by_index[i] : spec.default_value;
      if (has_named)
      {
         if (const auto found = named->find(spec.name); found != named->end())
         {
            // a colour may also be written as sRGB ("#ff8800", {"srgb": [...]}); it is stored linear
            const auto color = (spec.unit == ParameterUnit::Color) ? colortext::colorFromJson(*found, spec.default_value) : std::nullopt;
            value = color.value_or(parameterFromJson(*found, spec.default_value));
         }
      }
      node.values.push_back(clampToSpec(spec, value));
   }
   if (const auto found = data.find("pattern"); (found != data.end()) && found->is_object())
   {
      node.pattern.push_back(nodeFromJson(*found, library));
   }
   if (const auto found = data.find("ground"); (found != data.end()) && found->is_object())
   {
      node.ground = groundFromJson(*found);
   }
   if (const auto found = data.find("part_fixes"); found != data.end())
   {
      node.part_fixes = partFixesFromJson(*found);
   }
   return node;
}

json lightToJson(const Light& light)
{
   return {
      {"type", lightTypeName(light.type)},
      {"color", vectorToJson(light.color)},
      {"intensity", light.intensity},
      {"range", light.range},
      {"hotspot_degrees", light.hotspot_degrees},
      {"falloff_degrees", light.falloff_degrees},
      {"softness", light.softness},
      {"cast_shadows", light.cast_shadows},
   };
}

Light lightFromJson(const json& data)
{
   if (!data.is_object())
   {
      return defaultLight(LightType::Directional);
   }
   // a value the file leaves out gets what the editor would give a new light of the type
   Light light = defaultLight(lightTypeFromName(data.value("type", std::string())).value_or(LightType::Directional));
   light.color = colortext::colorFromJson(data.value("color", json()), light.color).value_or(light.color);
   light.intensity = data.value("intensity", light.intensity);
   light.range = data.value("range", light.range);
   light.hotspot_degrees = data.value("hotspot_degrees", light.hotspot_degrees);
   light.falloff_degrees = data.value("falloff_degrees", light.falloff_degrees);
   light.softness = data.value("softness", light.softness);
   light.cast_shadows = data.value("cast_shadows", light.cast_shadows);
   // the cone stays whole however a hand-edited file sets it
   clampLight(light);
   return light;
}

const char* kindName(SceneObject::Kind kind)
{
   switch (kind)
   {
      case SceneObject::Kind::Group:
         return kind_group;
      case SceneObject::Kind::Light:
         return kind_light;
      case SceneObject::Kind::Volume:
         return kind_volume;
      case SceneObject::Kind::Shape:
         break;
   }
   return kind_shape;
}

json volumeToJson(const VoxelVolume& volume, voxelcodec::Precision precision)
{
   return {
      {"size", json::array({volume.size.x, volume.size.y, volume.size.z})},
      {"origin", vectorToJson(volume.origin)},
      {"cell_size", volume.cell_size},
      {"data", encodeImage(voxelcodec::encode(volume, precision))},
   };
}

/// \brief reads a volume: the grid's placement from layout, the compressed distances from data.
std::optional<VoxelVolume> volumeFromJson(const json& layout, const json& data)
{
   const json& size = layout.value("size", json());
   const bool size_valid =
      size.is_array() && (size.size() == 3) && std::all_of(size.begin(), size.end(), [](const json& n) { return n.is_number_integer(); });
   if (!size_valid || !data.is_string())
   {
      return std::nullopt;
   }
   const auto bytes = decodeImage(data.get_ref<const std::string&>(), max_volume_bytes);
   if (!bytes)
   {
      return std::nullopt;
   }
   const glm::ivec3 samples{size[0].get<int>(), size[1].get<int>(), size[2].get<int>()};
   return voxelcodec::decode(
      *bytes, samples, vectorFromJson(layout.value("origin", json()), glm::vec3(0.0f)), layout.value("cell_size", 0.0f)
   );
}

/// \brief reads the layers of a sculpt object whose volume (the base) is already read, and adds them up into its
/// volume; true when there are none.
bool layersFromJson(const json& data, SceneObject& object)
{
   if (!data.is_object())
   {
      return true;
   }
   const json& list = data.value("layers", json());
   if (!list.is_array() || list.empty())
   {
      return true;
   }
   SculptLayers& layers = object.sculpt_layers;
   layers.base = object.volume;
   const VoxelVolume& base = *object.volume;
   const json layout = {
      {"size", json::array({base.size.x, base.size.y, base.size.z})}, {"origin", vectorToJson(base.origin)}, {"cell_size", base.cell_size}
   };
   for (const json& item : list)
   {
      if (!item.is_object())
      {
         return false;
      }
      const auto delta = volumeFromJson(layout, item.value("data", json()));
      if (!delta)
      {
         return false;
      }
      SculptLayer layer;
      layer.name = item.value("name", std::string("Layer"));
      layer.strength = std::clamp(item.value("strength", 1.0f), min_layer_strength, max_layer_strength);
      layer.visible = item.value("visible", true);
      layer.delta = sculptlayers::deltaFrom(*delta);
      layers.layers.push_back(std::move(layer));
   }
   layers.active = std::clamp(data.value("active", -1), -1, static_cast<int>(layers.layers.size()) - 1);
   object.volume = sculptlayers::compose(layers);
   return true;
}

json driveToJson(const Drive& drive)
{
   if (drive.kind == DriveKind::Clock)
   {
      return {
         {"kind", driveKindName(drive.kind)},
         {"period_seconds", drive.period_seconds},
         {"ticks_per_second", drive.ticks_per_second},
         {"flipped", drive.flipped},
      };
   }
   if (drive.kind == DriveKind::Swing)
   {
      return {
         {"kind", driveKindName(drive.kind)},
         {"driver", drive.driver_id},
         {"swing_degrees", drive.swing_degrees},
         {"flipped", drive.flipped},
      };
   }
   return {
      {"kind", driveKindName(drive.kind)},
      {"driver", drive.driver_id},
      {"angle_degrees", drive.angle_degrees},
      {"offset", drive.offset},
      {"flipped", drive.flipped},
   };
}

/// \brief reads a drive; without an angle the object is put at its driver from where it stands.
bool driveFromJson(const json& data, Drive& drive)
{
   const auto kind = data.is_object() ? driveKindFromName(data.value("kind", std::string())) : std::nullopt;
   if (!kind)
   {
      return false;
   }
   drive.kind = *kind;
   drive.driver_id = data.value("driver", 0);
   drive.angle_degrees = data.value("angle_degrees", 0.0f);
   drive.offset = data.value("offset", 0.0f);
   drive.flipped = data.value("flipped", false);
   drive.period_seconds = data.value("period_seconds", drive.period_seconds);
   drive.ticks_per_second = data.value("ticks_per_second", drive.ticks_per_second);
   drive.placed_by_hand = isPlacedByDriver(drive) && !data.contains("angle_degrees");
   drive.swing_degrees = data.value("swing_degrees", drive.swing_degrees);
   return hasDriver(drive) ? (drive.driver_id > 0) : (drive.period_seconds > 0.0f);
}

json objectToJson(const SceneObject& object, const NodeLibrary& library)
{
   json result;
   result["id"] = object.id;
   result["name"] = object.name;
   result["kind"] = kindName(object.kind);
   result["visible"] = object.visible;
   // a light takes no part in the combination, so it has no operation and no stack
   if (object.kind != SceneObject::Kind::Light)
   {
      result["operation"] = nodeToJson(object.operation, library);
   }

   auto modifiers = json::array();
   for (const auto& modifier : object.modifiers)
   {
      modifiers.push_back(nodeToJson(modifier, library));
   }
   result["modifiers"] = modifiers;

   result["transform"] = {
      {"position", vectorToJson(object.transform.position)},
      {"rotation_degrees", vectorToJson(object.transform.rotation_degrees)},
      {"scale", vectorToJson(object.transform.scale)},
   };
   // a driven object gets its turn from its driver or the clock, so the file does not change with the hour it is saved at
   if ((object.transform.turn_degrees != 0.0f) && (object.drive.kind == DriveKind::None))
   {
      result["transform"]["turn_degrees"] = object.transform.turn_degrees;
   }
   if (object.drive.kind != DriveKind::None)
   {
      result["drive"] = driveToJson(object.drive);
   }

   if (object.kind == SceneObject::Kind::Light)
   {
      result["light"] = lightToJson(object.light);
      return result;
   }
   if ((object.kind == SceneObject::Kind::Volume) && object.volume)
   {
      // with layers the file holds the base and each layer's change; loading adds them up again. Distances are kept
      // fine everywhere, not only near today's surface: a layer, or a stroke made after opening the file, moves the
      // surface to where they are large, and coarse steps there would come back as a faint, grainy sculpt.
      const SculptLayers& layers = object.sculpt_layers;
      constexpr auto precision = voxelcodec::Precision::Everywhere;
      result["volume"] = volumeToJson(layers.base ? *layers.base : *object.volume, precision);
      if (layers.base)
      {
         json list = json::array();
         for (const SculptLayer& layer : layers.layers)
         {
            list.push_back({
               {"name", layer.name},
               {"strength", layer.strength},
               {"visible", layer.visible},
               {"data", encodeImage(voxelcodec::encode(sculptlayers::deltaVolume(layer.delta, *layers.base), precision))},
            });
         }
         result["sculpt_layers"] = {{"active", layers.active}, {"layers", std::move(list)}};
      }
      if (object.sculpt_mask.matches(*object.volume) && !object.sculpt_mask.empty())
      {
         result["sculpt_mask"] = encodeImage(voxelcodec::encode(sculptmask::toVolume(object.sculpt_mask, *object.volume)));
      }
      if (object.sculpt_paint.matches(*object.volume) && !object.sculpt_paint.empty())
      {
         // red, green, blue and coverage, each stored like a mask
         json channels = json::array();
         for (int channel = 0; channel < 4; ++channel)
         {
            const auto grid = sculptpaint::channel(object.sculpt_paint, channel);
            channels.push_back(encodeImage(voxelcodec::encode(sculptmask::toVolume(grid, *object.volume))));
         }
         result["sculpt_paint"] = std::move(channels);
      }
   }
   if ((object.kind == SceneObject::Kind::Shape) || (object.kind == SceneObject::Kind::Volume))
   {
      if (object.kind == SceneObject::Kind::Shape)
      {
         result["shape"] = nodeToJson(object.shape, library);
      }
      auto layers = json::array();
      for (const auto& layer : object.material)
      {
         json entry = {
            {"look", nodeToJson(layer.look, library)},
            {"amount", layer.amount},
            {"invert_mask", layer.invert_mask},
            {"space", materialSpaceName(layer.space)}
         };
         const auto& im = layer.image;
         if (im.bytes)
         {
            entry["image"] = {
               {"data", encodeImage(*im.bytes)},
               {"name", im.name},
               {"projection", im.projection},
               {"width", im.width},
               {"angle", im.angle},
               {"x", im.x},
               {"y", im.y},
               {"opacity", im.opacity},
               {"repeat", im.repeat}
            };
            if (im.part >= 0)
            {
               entry["image"]["part"] = im.part;
            }
         }
         if (!layer.mask.type_id.empty())
         {
            entry["mask"] = nodeToJson(layer.mask, library);
         }
         if (!layer.bump.empty())
         {
            json bump = nodeToJson(layer.bump.pattern, library);
            bump["strength"] = layer.bump.strength;
            bump["shade"] = layer.bump.shade;
            entry["bump"] = std::move(bump);
         }
         layers.push_back(entry);
      }
      result["material"] = layers;
   }
   else
   {
      auto children = json::array();
      for (const auto& child : object.children)
      {
         children.push_back(objectToJson(child, library));
      }
      result["children"] = children;
   }
   return result;
}

bool objectFromJson(const json& data, const NodeLibrary& library, SceneObject& object, std::string& error)
{
   if (!data.is_object())
   {
      error = "a scene object is not a JSON object";
      return false;
   }
   object.id = data.value("id", 0);
   object.name = data.value("name", std::string());
   const auto kind = data.value("kind", std::string(kind_shape));
   object.kind = (kind == kind_group)    ? SceneObject::Kind::Group
                 : (kind == kind_light)  ? SceneObject::Kind::Light
                 : (kind == kind_volume) ? SceneObject::Kind::Volume
                                         : SceneObject::Kind::Shape;
   object.visible = data.value("visible", true);
   if (const auto found = data.find("operation"); found != data.end())
   {
      object.operation = nodeFromJson(*found, library);
   }
   if (const auto found = data.find("modifiers"); (found != data.end()) && found->is_array())
   {
      for (const auto& modifier : *found)
      {
         object.modifiers.push_back(nodeFromJson(modifier, library));
      }
   }

   const Transform identity;
   if (const auto found = data.find("transform"); (found != data.end()) && found->is_object())
   {
      object.transform.position = vectorFromJson(found->value("position", json()), identity.position);
      object.transform.rotation_degrees = vectorFromJson(found->value("rotation_degrees", json()), identity.rotation_degrees);
      object.transform.scale = vectorFromJson(found->value("scale", json()), identity.scale);
      object.transform.turn_degrees = found->value("turn_degrees", identity.turn_degrees);
   }
   if (const auto found = data.find("drive"); (found != data.end()) && !driveFromJson(*found, object.drive))
   {
      error = "the drive of \"" + object.name +
              "\" needs a kind (mesh, axle, escapement, swing or clock) and a driver, or for clock a period_seconds above 0";
      return false;
   }

   if (object.kind == SceneObject::Kind::Light)
   {
      object.light = lightFromJson(data.value("light", json()));
      object.modifiers.clear();
      return true;
   }
   if (object.kind == SceneObject::Kind::Volume)
   {
      const auto found = data.find("volume");
      if ((found == data.end()) || !found->is_object() || !found->contains("data") || !found->at("data").is_string())
      {
         error = "a sculpted object has no volume data";
         return false;
      }
      auto volume = volumeFromJson(*found, found->at("data"));
      if (!volume)
      {
         error = "the volume of sculpted object \"" + object.name + "\" is damaged";
         return false;
      }
      object.volume = std::make_shared<const VoxelVolume>(std::move(*volume));
      if (!layersFromJson(data.value("sculpt_layers", json()), object))
      {
         error = "the sculpt layers of \"" + object.name + "\" are damaged";
         return false;
      }
      if (const auto mask = data.find("sculpt_mask"); mask != data.end())
      {
         const auto values = volumeFromJson(*found, *mask);
         if (!values)
         {
            error = "the mask of \"" + object.name + "\" is damaged";
            return false;
         }
         object.sculpt_mask = sculptmask::fromVolume(*values);
      }
      if (const auto paint = data.find("sculpt_paint"); paint != data.end())
      {
         std::vector<sculptmask::Mask> channels;
         for (const json& item : paint->is_array() ? *paint : json::array())
         {
            if (const auto values = volumeFromJson(*found, item))
            {
               channels.push_back(sculptmask::fromVolume(*values));
            }
         }
         if (channels.size() != 4)
         {
            error = "the painted colour of \"" + object.name + "\" is damaged";
            return false;
         }
         object.sculpt_paint = sculptpaint::fromChannels(channels[0], channels[1], channels[2], channels[3]);
      }
   }
   if ((object.kind == SceneObject::Kind::Shape) || (object.kind == SceneObject::Kind::Volume))
   {
      if (const auto found = data.find("shape"); (object.kind == SceneObject::Kind::Shape) && (found != data.end()))
      {
         object.shape = nodeFromJson(*found, library);
      }
      if (const auto found = data.find("material"); (found != data.end()) && found->is_array())
      {
         for (const auto& entry : *found)
         {
            MaterialLayer layer;
            layer.look = nodeFromJson(entry.value("look", json()), library);
            if (const auto mask = entry.find("mask"); mask != entry.end())
            {
               layer.mask = nodeFromJson(*mask, library);
            }
            if (const auto bump = entry.find("bump"); (bump != entry.end()) && bump->is_object())
            {
               layer.bump.pattern = nodeFromJson(*bump, library);
               layer.bump.strength = bump->value("strength", layer.bump.strength);
               layer.bump.shade = std::clamp(bump->value("shade", layer.bump.shade), 0.0f, 1.0f);
            }
            if (entry.contains("image"))
            {
               const auto& image = entry.at("image");
               auto& im = layer.image;
               im.bytes = decodeImage(image.at("data").get_ref<const std::string&>());
               im.name = image.value("name", "Image");
               im.projection = image.value("projection", 0);
               im.width = image.value("width", 50.f);
               im.angle = image.value("angle", 0.f);
               im.x = image.value("x", 0.f);
               im.y = image.value("y", 0.f);
               im.opacity = image.value("opacity", 1.f);
               im.repeat = image.value("repeat", true);
               im.part = image.value("part", -1);
               if (!im.bytes || im.projection < 0 || im.projection > image_projection_surface || im.part < -1 ||
                   !(im.width >= 0.001f && im.width <= 1000000.f) || !(im.opacity >= 0 && im.opacity <= 1))
               {
                  error = "Invalid material image";
                  return false;
               }
            }
            layer.amount = entry.value("amount", 1.0f);
            layer.invert_mask = entry.value("invert_mask", false);
            // layers from before the setting followed the modifiers; keep their look
            layer.space = materialSpaceFromName(entry.value("space", std::string())).value_or(MaterialSpace::FollowModifiers);
            object.material.push_back(std::move(layer));
         }
      }
      else if ((found != data.end()) && found->is_object())
      {
         // scenes from before material layers kept one colour, roughness and metallic per shape
         object.material = {basicMaterial(
            library,
            vectorFromJson(found->value("color", json()), glm::vec3(0.75f, 0.75f, 0.78f)),
            found->value("roughness", 0.45f),
            found->value("metallic", 0.0f)
         )};
      }
      return true;
   }

   if (const auto found = data.find("children"); (found != data.end()) && found->is_array())
   {
      for (const auto& child_data : *found)
      {
         SceneObject child;
         if (!objectFromJson(child_data, library, child, error))
         {
            return false;
         }
         object.children.push_back(std::move(child));
      }
   }
   return true;
}

void collectIds(const SceneObject& object, std::vector<int>& ids)
{
   ids.push_back(object.id);
   for (const auto& child : object.children)
   {
      collectIds(child, ids);
   }
}
}  // namespace

nlohmann::json partFixesToJson(const std::vector<SurfacePartFix>& fixes)
{
   auto result = json::array();
   for (const auto& fix : fixes)
   {
      result.push_back(
         {{"part", fix.part},
          {"from_other_end", fix.from_other_end},
          {"reversed", fix.reversed},
          {"seam_turn_degrees", fix.seam_turn_degrees}}
      );
   }
   return result;
}

namespace
{
/// \brief calls use(object, volume) for every sculpt among objects of a scene file, in the order of the file.
template <typename Json, typename Use>
void forEachSculpt(Json& objects, const Use& use)
{
   if (!objects.is_array())
   {
      return;
   }
   for (auto& object : objects)
   {
      if (!object.is_object())
      {
         continue;
      }
      if (const auto volume = object.find("volume"); (volume != object.end()) && volume->is_object())
      {
         use(object, *volume);
      }
      if (const auto children = object.find("children"); children != object.end())
      {
         forEachSculpt(*children, use);
      }
   }
}

/// \brief keeps the data of equal sculpts once; the copies name the object that has it. True when there are sculpts.
bool shareSculpts(json& objects)
{
   bool any = false;
   std::map<std::string, int> kept;
   forEachSculpt(
      objects,
      [&](const json& object, json& volume)
      {
         any = true;
         const auto [found, first] = kept.try_emplace(volume.at("data").get_ref<const std::string&>(), object.at("id").get<int>());
         if (!first)
         {
            volume.erase("data");
            volume[same_as] = found->second;
         }
      }
   );
   return any;
}

/// \brief gives the copies of a sculpt its data back.
void unshareSculpts(json& objects)
{
   std::map<int, std::string> kept;
   forEachSculpt(
      objects,
      [&](const json& object, json& volume)
      {
         if (const auto data = volume.find("data"); (data != volume.end()) && data->is_string())
         {
            kept.emplace(object.value("id", 0), data->get<std::string>());
         }
         else if (const auto other = kept.find(volume.value(same_as, 0)); other != kept.end())
         {
            volume["data"] = other->second;
         }
      }
   );
}

bool hasSharedSculpts(const json& objects)
{
   bool shared = false;
   forEachSculpt(objects, [&](const json&, const json& volume) { shared = shared || volume.contains(same_as); });
   return shared;
}
}  // namespace

nlohmann::json sceneToJson(const Scene& scene, const NodeLibrary& library)
{
   auto objects = json::array();
   for (const auto& child : scene.root().children)
   {
      objects.push_back(objectToJson(child, library));
   }

   json result;
   result["format"] = format_name;
   result["version"] = shareSculpts(objects) ? format_version : format_version_without_sculpts;
   result["next_id"] = scene.nextId();
   result["objects"] = objects;
   if (scene.picture != PictureLook{})
   {
      result["picture"] = pictureToJson(scene.picture);
   }
   if (scene.animation != Animation{})
   {
      result["animation"] = animationToJson(scene);
   }
   for (const auto& ref : scene.references)
   {
      if (!ref.bytes || ref.bytes->empty())
      {
         continue;
      }
      using Plane = ImageReference::Plane;
      const char* plane = ref.plane == Plane::Top ? "top" : ref.plane == Plane::Left ? "left" : "front";
      result["references"].push_back(
         {{"name", ref.name},
          {"plane", plane},
          {"center", vectorToJson(ref.center)},
          {"width_mm", ref.width_mm},
          {"opacity", ref.opacity},
          {"visible", ref.visible},
          {"image_base64", encodeImage(*ref.bytes)}}
      );
   }
   return result;
}

bool sceneFromJson(const nlohmann::json& json_data, const NodeLibrary& library, Scene& scene, std::string& error)
{
   try
   {
      if (!json_data.is_object() || (json_data.value("format", std::string()) != format_name))
      {
         error = "this is not an isoform scene";
         return false;
      }
      const auto version = json_data.value("version", 0);
      if (version > format_version)
      {
         error = "the scene was saved by a newer version (format " + std::to_string(version) + ")";
         return false;
      }

      Scene loaded;
      if (const auto refs = json_data.find("references"); refs != json_data.end())
      {
         if (!refs->is_array())
         {
            error = "expected an array of image references";
            return false;
         }
         for (const auto& item : *refs)
         {
            ImageReference ref;
            ref.name = item.at("name").get<std::string>();
            const auto plane = item.at("plane").get<std::string>();
            if (plane == "left")
            {
               ref.plane = ImageReference::Plane::Left;
            }
            else if (plane == "top")
            {
               ref.plane = ImageReference::Plane::Top;
            }
            else if (plane != "front")
            {
               error = "unknown reference plane";
               return false;
            }
            ref.center = vectorFromJson(item.at("center"), glm::vec3(0));
            ref.width_mm = item.at("width_mm").get<float>();
            ref.opacity = item.value("opacity", ref.opacity);
            ref.visible = item.value("visible", true);
            ref.bytes = decodeImage(item.at("image_base64").get_ref<const std::string&>());
            if (!ref.bytes || !(ref.width_mm > 0 && ref.width_mm <= 1000000) || !(ref.opacity >= 0 && ref.opacity <= 1) ||
                !std::isfinite(ref.center.x) || !std::isfinite(ref.center.y) || !std::isfinite(ref.center.z))
            {
               error = "invalid image reference data or placement";
               return false;
            }
            loaded.references.push_back(std::move(ref));
         }
      }
      if (const auto found = json_data.find("objects"); (found != json_data.end()) && found->is_array())
      {
         json whole;
         if (hasSharedSculpts(*found))
         {
            whole = *found;
            unshareSculpts(whole);
         }
         for (const auto& object_data : whole.is_null() ? *found : whole)
         {
            SceneObject object;
            if (!objectFromJson(object_data, library, object, error))
            {
               return false;
            }
            loaded.root().children.push_back(std::move(object));
         }
      }

      if (const auto found = json_data.find("picture"); (found != json_data.end()) && found->is_object())
      {
         loaded.picture = pictureFromJson(*found);
      }
      if (const auto found = json_data.find("animation"); found != json_data.end())
      {
         if (!found->is_object() || !animationFromJson(*found, loaded.animation, error))
         {
            error = error.empty() ? "expected an animation object" : error;
            return false;
         }
      }

      // ids must stay unique and stay below the counter, or new objects would collide with loaded ones
      std::vector<int> ids;
      for (const auto& child : loaded.root().children)
      {
         collectIds(child, ids);
      }
      std::sort(ids.begin(), ids.end());
      if ((!ids.empty() && (ids.front() <= 0)) || (std::adjacent_find(ids.begin(), ids.end()) != ids.end()))
      {
         error = "the scene has missing or duplicate object ids";
         return false;
      }
      const auto highest_id = ids.empty() ? 0 : ids.back();
      loaded.setNextId(std::max(json_data.value("next_id", 1), highest_id + 1));
      geartrain::settle(loaded, library);
      geartrain::showTime(loaded, library, loaded.animation.time_of_day);

      scene = std::move(loaded);
      return true;
   }
   catch (const json::exception& exception)
   {
      error = std::string("the scene file is damaged: ") + exception.what();
      return false;
   }
}

bool saveScene(const std::filesystem::path& path, const Scene& scene, const NodeLibrary& library, std::string& error)
{
   std::ofstream stream(path, std::ios::binary);
   if (!stream)
   {
      error = "cannot write " + path.generic_string();
      return false;
   }
   stream << sceneToJson(scene, library).dump(json_indent) << '\n';
   if (!stream)
   {
      error = "writing " + path.generic_string() + " failed";
      return false;
   }
   return true;
}

std::expected<json, std::string> readSceneJson(const std::filesystem::path& path)
{
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      return std::unexpected("cannot open " + path.generic_string());
   }
   auto data = json::parse(stream, nullptr, false);
   if (data.is_discarded())
   {
      return std::unexpected(path.generic_string() + " is not valid JSON");
   }
   return data;
}

bool loadScene(const std::filesystem::path& path, const NodeLibrary& library, Scene& scene, std::string& error)
{
   const auto data = readSceneJson(path);
   if (!data)
   {
      error = data.error();
      return false;
   }
   return sceneFromJson(*data, library, scene, error);
}
