#include "core/shadertoyexport.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"

namespace
{
constexpr auto max_antialiasing = 4;      // 16 samples per pixel is already slow for detailed scenes
constexpr auto min_ray_length = 1000.0f;  // millimetres, so small scenes still reach the horizon
constexpr auto ray_length_per_distance = 8.0f;
constexpr auto min_view_degrees = 1.0f;
constexpr auto max_view_degrees = 170.0f;

// the camera, the floor and mainImage; the constants before it come from the export options
constexpr auto main_image_code = R"(
const float GRID_SPACING = 10.0;  // millimetres, like the lines of a print bed

vec3 cameraPosition()
{
   float yaw = radians(CAMERA_YAW_DEGREES);
   float pitch = radians(CAMERA_PITCH_DEGREES);
   if (ORBIT_WITH_MOUSE && ((iMouse.x > 0.0) || (iMouse.y > 0.0)))
   {
      // the centre of the image keeps the exported view; dragging sideways turns, up and down tilts
      yaw += (iMouse.x / iResolution.x - 0.5) * 6.2831853;
      pitch += (iMouse.y / iResolution.y - 0.5) * 3.1415927;
   }
   // straight up or down the camera has no sideways direction
   pitch = clamp(pitch, -1.45, 1.45);
   if (AUTO_ROTATE)
   {
      yaw += 0.3 * iTime;
   }
   // yaw 0 looks from -Y towards +Y, like a front view; Z is up
   return CAMERA_TARGET + CAMERA_DISTANCE * vec3(sin(yaw) * cos(pitch), -cos(yaw) * cos(pitch), sin(pitch));
}

vec3 shadeFloor(vec3 p, vec3 rd, float t, float pixel_angle)
{
   float shadow = softShadow(p + vec3(0.0, 0.0, 0.01), lightKeyDirection(), 0.05, RAY_LENGTH, 10.0, false);
   float occlusion = ambientOcclusion(p, vec3(0.0, 0.0, 1.0));

   // lines fade out where a pixel covers a good part of a grid cell, so the distance does not flicker
   float footprint = t * pixel_angle;
   vec2 to_line = abs(fract(p.xy / GRID_SPACING + 0.5) - 0.5) * GRID_SPACING;
   float line = 1.0 - smoothstep(0.0, footprint, min(to_line.x, to_line.y));
   line *= 1.0 - smoothstep(0.05, 0.3, footprint / GRID_SPACING);

   vec3 albedo = mix(vec3(0.36), vec3(0.24), line);
   vec3 color = albedo * (max(lightKeyDirection().z, 0.0) * shadow * vec3(1.0, 0.96, 0.9) * 1.6 + vec3(0.32, 0.36, 0.42)) * occlusion;
   float haze = 1.0 - exp(-2.0 * t / RAY_LENGTH);
   return mix(color, background(rd), haze);
}

vec3 renderRay(vec3 ro, vec3 rd, float pixel_angle)
{
   float t_floor = -1.0;
#ifndef SCENE_HAS_WATER
   // water covers the floor, and what lies under its level must be found
   if (GROUND_SHADOW && (ro.z > 0.0) && (rd.z < 0.0))
   {
      t_floor = -ro.z / rd.z;
   }
#endif
   float t_far = (t_floor > 0.0) ? min(t_floor, RAY_LENGTH) : RAY_LENGTH;
   float t = raymarch(ro, rd, 0.0, t_far);
#ifdef SCENE_HAS_WATER
   // the camera is taken to be above the water
   float t_water = waterHit(ro, rd, 0.0, (t > 0.0) ? t : 1.0e6, false);
   if (t_water > 0.0)
   {
      water_detail = t_water * pixel_angle / sqrt(max(abs(rd.z), 0.01));
      enterWater(ro.xy + rd.xy * t_water);
      return shadeWater(ro, rd, t_water, RAY_LENGTH, false);
   }
#endif
   if (t > 0.0)
   {
      vec3 p = ro + rd * t;
      surface_normal = sceneNormal(p, t);
      surface_ray = rd;
      vec3 behind;
      vec3 color = shadeHit(ro, rd, t, t_far, surface_normal, mapSurface(p), behind, false);
      return color + behind * ((t_floor > 0.0) ? shadeFloor(ro + rd * t_floor, rd, t_floor, pixel_angle) : background(rd));
   }
   if (t_floor > 0.0)
   {
      return shadeFloor(ro + rd * t_floor, rd, t_floor, pixel_angle);
   }
   return background(rd);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
   vec3 ro = cameraPosition();
   vec3 forward = normalize(CAMERA_TARGET - ro);
   vec3 right = normalize(cross(forward, vec3(0.0, 0.0, 1.0)));
   vec3 up = cross(right, forward);
   float pixel_angle = 2.0 / (iResolution.y * LENS_ZOOM);

   vec3 color = vec3(0.0);
   for (int i = 0; i < ANTIALIASING; i++)
   {
      for (int j = 0; j < ANTIALIASING; j++)
      {
         vec2 offset = (vec2(float(i), float(j)) + 0.5) / float(ANTIALIASING) - 0.5;
         vec2 uv = (2.0 * (fragCoord + offset) - iResolution.xy) / iResolution.y;
         vec3 rd = normalize(uv.x * right + uv.y * up + LENS_ZOOM * forward);
         color += renderRay(ro, rd, pixel_angle);
      }
   }
   color /= float(ANTIALIASING * ANTIALIASING);
   fragColor = vec4(toDisplay(color), 1.0);
}
)";

/// \brief writes a float literal GLSL reads as a float.
std::string floatText(float value)
{
   char buffer[64];
   std::snprintf(buffer, sizeof(buffer), "%.6g", value);
   std::string text(buffer);
   if (text.find_first_of(".e") == std::string::npos)
   {
      text += ".0";
   }
   return text;
}

std::string boolText(bool value)
{
   return value ? "true" : "false";
}

/// \brief turns any text into comment lines.
std::string commentLines(const std::string& text)
{
   std::string comment = "// ";
   for (const auto c : text)
   {
      comment += (c == '\n') ? std::string("\n// ") : std::string(1, c);
   }
   return comment + "\n";
}
/// \brief hides every visible sculpt object below this one and collects their names.
void hideSculpts(SceneObject& object, std::vector<std::string>& names)
{
   for (auto& child : object.children)
   {
      if (child.visible && (child.kind == SceneObject::Kind::Volume))
      {
         child.visible = false;
         names.push_back(child.name);
      }
      hideSculpts(child, names);
   }
}

/// \brief the objects that do not stand still while the scene plays.
struct Movers
{
   std::set<int> moving;   //!< may go anywhere
   std::set<int> turning;  //!< only turn about their own axis
};

Movers moversOf(const Scene& scene)
{
   Movers movers;
   for (const int id : geartrain::turnedByOthers(scene))
   {
      movers.turning.insert(id);
   }
   for (const auto& track : scene.animation.tracks)
   {
      (track.target == "turn" ? movers.turning : movers.moving).insert(track.object_id);
   }
   return movers;
}

/// \brief the box around everything a box sweeps when it turns about an axis (a unit vector) through a point.
Bounds sweptBox(const Bounds& box, const glm::vec3& point, const glm::vec3& axis)
{
   float low = std::numeric_limits<float>::max();
   float high = std::numeric_limits<float>::lowest();
   float radius = 0.0f;
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec3 away =
         glm::vec3((corner & 1) ? box.max.x : box.min.x, (corner & 2) ? box.max.y : box.min.y, (corner & 4) ? box.max.z : box.min.z) -
         point;
      const float along = glm::dot(away, axis);
      low = std::min(low, along);
      high = std::max(high, along);
      radius = std::max(radius, glm::length(away - along * axis));
   }
   const glm::vec3 half = radius * glm::sqrt(glm::max(1.0f - axis * axis, 0.0f));
   const glm::vec3 first = point + low * axis;
   const glm::vec3 last = point + high * axis;
   return {glm::min(first, last) - half, glm::max(first, last) + half};
}

enum class Boxes
{
   Hold,   //!< everything stays inside the boxes as they are now
   Leave,  //!< something may leave them
};

/// \brief makes the boxes hold while the scene plays: they were measured where everything stands at one moment, and
/// skipping a part by such a box would cut it off elsewhere. The box of a part that only turns grows to all it sweeps, and
/// the groups around it grow along; boxes of parts that go anywhere are left out, with those of the groups around them.
/// \param carried true below a mover: the box moves with it
/// \param bent true below modifiers, which may put the part elsewhere than its own transform says
Boxes keepBoxesTrue(const Scene& scene, const SceneObject& object, const Movers& movers, bool carried, bool bent, ObjectBoundsMap& bounds)
{
   const bool turns = movers.turning.contains(object.id);
   bent = bent || !object.modifiers.empty();
   const bool sweeps = turns && !carried && !bent && !movers.moving.contains(object.id);
   bool leaves = !sweeps && (carried || turns || movers.moving.contains(object.id));
   const auto own = bounds.find(object.id);
   for (const auto& child : object.children)
   {
      const bool child_carried = carried || turns || movers.moving.contains(object.id);
      const bool child_leaves = keepBoxesTrue(scene, child, movers, child_carried, bent, bounds) == Boxes::Leave;
      leaves = leaves || (child_leaves && !child_carried);
      if (const auto box = bounds.find(child.id); (own != bounds.end()) && (box != bounds.end()))
      {
         own->second = {glm::min(own->second.min, box->second.min), glm::max(own->second.max, box->second.max)};
      }
   }
   if (leaves)
   {
      bounds.erase(object.id);
      return Boxes::Leave;
   }
   if (sweeps && (own != bounds.end()))
   {
      const glm::mat4 world = scene.worldMatrix(object.id);
      own->second = sweptBox(own->second, glm::vec3(world[3]), glm::normalize(glm::vec3(world[2])));
   }
   return Boxes::Hold;
}
}  // namespace

void lookThrough(ShadertoyOptions& options, const ShotCamera& camera)
{
   const glm::vec3 away = camera.eye - camera.target;
   options.camera_target = camera.target;
   options.camera_distance = std::max(glm::length(away), 1.0f);
   options.camera_yaw_degrees = glm::degrees(std::atan2(away.x, -away.y));
   options.camera_pitch_degrees = glm::degrees(std::asin(std::clamp(away.z / options.camera_distance, -1.0f, 1.0f)));
   // the camera's angle spans the width of the picture, and Shadertoy shows 16 to 9
   constexpr float height_per_width = 9.0f / 16.0f;
   options.view_degrees = 2.0f * glm::degrees(std::atan(height_per_width * std::tan(glm::radians(0.5f * camera.horizontal_degrees))));
}

std::string exportShadertoy(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds)
{
   // sculpted objects are sampled grids in 3D textures, which a Shadertoy cannot load
   Scene shown = scene;
   std::vector<std::string> sculpts;
   hideSculpts(shown.root(), sculpts);
   const auto animated = animation::moves(scene);
   const auto follows_clock = geartrain::hasClock(scene);
   ObjectBoundsMap still_bounds;
   if (animated && (bounds != nullptr))
   {
      still_bounds = *bounds;
      keepBoxesTrue(scene, scene.root(), moversOf(scene), false, false, still_bounds);
   }
   auto generated = animated ? generateAnimatedSceneCode(shown, library, (bounds != nullptr) ? &still_bounds : nullptr)
                             : generateSceneCode(shown, library, ParameterBinding::Baked, bounds);
   for (const auto& name : sculpts)
   {
      generated.errors.push_back(
         "sculpt object \"" + name + "\": it holds sampled data, which Shadertoy code cannot carry; export it as STL instead"
      );
   }

   std::string text;
   text += "// Made with isoform " APP_VERSION ", a signed distance field modeler.\n";
   text += "// Units are millimetres and Z points up.\n";
   if (options.orbit_with_mouse)
   {
      text += "// Drag with the mouse to orbit the camera.\n";
   }
   if (animated)
   {
      if (follows_clock)
      {
         text += "// It shows your local time (iDate).\n";
      }
      text += scene.animation.tracks.empty()
                 ? std::string()
                 : "// The scene is animated: it plays with iTime" + std::string(scene.animation.loop ? " and loops" : "") + ".\n";
   }
   text += "// Paste this into the Image tab of a new Shadertoy.\n";
   for (const auto& error : generated.errors)
   {
      text += commentLines("Left out: " + error);
   }
   for (const auto& warning : generated.warnings)
   {
      text += commentLines("Note: " + warning);
   }
   text += "\n";
   text += generated.code;
   text += "\n";
   text += embeddedText("shaders/shading.glsl");
   text += "\n";

   const auto ray_length = std::max(min_ray_length, ray_length_per_distance * options.camera_distance);
   const auto& target = options.camera_target;
   text += "const vec3 CAMERA_TARGET = vec3(" + floatText(target.x) + ", " + floatText(target.y) + ", " + floatText(target.z) + ");\n";
   text += "const float CAMERA_DISTANCE = " + floatText(options.camera_distance) + ";\n";
   text += "const float CAMERA_YAW_DEGREES = " + floatText(options.camera_yaw_degrees) + ";\n";
   text += "const float CAMERA_PITCH_DEGREES = " + floatText(options.camera_pitch_degrees) + ";\n";
   text += "const float RAY_LENGTH = " + floatText(ray_length) + ";\n";
   text += "const bool ORBIT_WITH_MOUSE = " + boolText(options.orbit_with_mouse) + ";\n";
   text += "const bool AUTO_ROTATE = " + boolText(options.auto_rotate) + ";\n";
   text += "const bool GROUND_SHADOW = " + boolText(options.ground_shadow) + ";\n";
   text += "const int ANTIALIASING = " + std::to_string(std::clamp(options.antialiasing, 1, max_antialiasing)) + ";\n";
   const float zoom = 1.0f / std::tan(glm::radians(0.5f * std::clamp(options.view_degrees, min_view_degrees, max_view_degrees)));
   text += "const float LENS_ZOOM = " + floatText(zoom) + ";  // 2.0 is roughly a 53 degree vertical field of view\n";
   std::string main_image = main_image_code;
   if (animated)
   {
      // the same scene time the editor's timeline shows (animation::sceneTime)
      const auto duration = floatText(std::max(scene.animation.duration, Animation::min_duration));
      text += "const float ANIMATION_DURATION = " + duration + ";  // seconds\n";
      text += "const bool ANIMATION_LOOP = " + boolText(scene.animation.loop) + ";\n";
      const std::string entry = "void mainImage(out vec4 fragColor, in vec2 fragCoord)\n{\n";
      main_image.replace(
         main_image.find(entry),
         entry.size(),
         entry + (follows_clock ? "   time_of_day = iDate.w;\n" : "") +
            "   animateScene(ANIMATION_LOOP ? mod(iTime, ANIMATION_DURATION) : min(iTime, ANIMATION_DURATION));\n"
      );
   }
   text += main_image;
   return text;
}
