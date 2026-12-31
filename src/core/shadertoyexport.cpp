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
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/embeddedfiles.h"
#include "core/shadergenerator.h"

namespace
{
constexpr auto max_antialiasing = 4;      // 16 samples per pixel is already slow for detailed scenes
constexpr auto min_ray_length = 1000.0f;  // millimetres, so small scenes still reach the horizon
constexpr auto ray_length_per_distance = 8.0f;
constexpr std::size_t longest_browser_shader = 250'000;  // characters; Firefox takes 262143, with what Shadertoy adds
constexpr auto min_view_degrees = 1.0f;
constexpr auto max_view_degrees = 170.0f;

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

/// \brief adds ZERO to the first number of every loop, so no compiler writes it out turn by turn.
std::string withLoopsKept(const std::string& text)
{
   static const std::regex loop_start(R"(for \(int (\w+) = 0;)");
   static const std::regex other_loop_start(R"(for \(int (\w+) = (-?[0-9]+);)");
   static const std::regex loop_zero(R"(#define (SURFACE_LOOP_ZERO|SHADING_ZERO) [^\n]*)");
   auto kept = std::regex_replace(text, loop_zero, "#define $1 ZERO");
   kept = std::regex_replace(kept, loop_start, "for (int $1 = ZERO;");
   return std::regex_replace(kept, other_loop_start, "for (int $1 = $2 + ZERO;");
}

/// \brief one line of code without the spaces that separate nothing. Those beside + and - stay, as two signs in a row
/// would become another operator, and so do all of a preprocessor line.
std::string withoutSpareSpaces(std::string_view line)
{
   constexpr std::string_view separators = ",;:?=*/<>&|(){}[]";
   if (line.starts_with('#'))
   {
      return std::string(line);
   }
   std::string kept;
   for (std::size_t i = 0; i < line.size(); ++i)
   {
      const auto spare = (line[i] == ' ') && (separators.contains(line[i - 1]) || separators.contains(line[i + 1]));
      if (!spare)
      {
         kept += line[i];
      }
   }
   return kept;
}

/// \brief the same code without comments, indentation and spare spaces. The comment lines it starts with stay.
std::string withoutLayout(const std::string& text)
{
   const auto head = text.find("\n\n") + 1;
   std::string kept = text.substr(0, head) + "// Comments and indentation are left out, as browsers refuse longer shaders.\n";
   for (auto start = head; start < text.size();)
   {
      const auto end = std::min(text.find('\n', start), text.size());
      auto line = std::string_view(text).substr(start, end - start);
      start = end + 1;
      line = line.substr(0, line.find("//"));
      const auto first = line.find_first_not_of(" \t\r");
      if (first == std::string_view::npos)
      {
         continue;
      }
      line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
      kept.append(withoutSpareSpaces(line)).append("\n");
   }
   return kept;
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

/// \brief how far the farthest corner of all boxes is from a point.
float farthestCorner(const ObjectBoundsMap& bounds, const glm::vec3& point)
{
   float farthest = 0.0f;
   for (const auto& [id, box] : bounds)
   {
      farthest = std::max(farthest, glm::length(glm::max(glm::abs(box.min - point), glm::abs(box.max - point))));
   }
   return farthest;
}
constexpr const char* made_with =
   "// Made with isoform " APP_VERSION ", a signed distance field modeler: https://github.com/varnholt/isoform\n";

enum class Tab
{
   Image,
   BufferA,
};

/// \brief the scene and its shading, with a heading that says where to paste them.
std::string
sceneText(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds, Tab tab)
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
   auto generated = generateShadertoyCode(shown, library, (animated && (bounds != nullptr)) ? &still_bounds : bounds);
   for (const auto& name : sculpts)
   {
      generated.errors.push_back(
         "sculpt object \"" + name + "\": it holds sampled data, which Shadertoy code cannot carry; export it as STL instead"
      );
   }

   std::string text;
   text += made_with;
   text += "// Units are millimetres and Z points up.\n";
   if (options.orbit_with_mouse)
   {
      text += "// Drag with the mouse to orbit the camera.\n";
   }
   if (animated && (tab == Tab::Image))
   {
      if (follows_clock)
      {
         text += "// It shows your local time (iDate).\n";
      }
      text += scene.animation.tracks.empty()
                 ? std::string()
                 : "// The scene is animated: it plays with iTime" + std::string(scene.animation.loop ? " and loops" : "") + ".\n";
   }
   text += (tab == Tab::Image) ? "// Paste this into the Image tab of a new Shadertoy.\n"
                               : "// Paste this into the Buffer A tab of a new Shadertoy and set its iChannel0 to Buffer A.\n";
   for (const auto& error : generated.errors)
   {
      text += commentLines("Left out: " + error);
   }
   for (const auto& warning : generated.warnings)
   {
      text += commentLines("Note: " + warning);
   }
   text += "\n";
   text +=
      "// always 0, which the compiler cannot know: a loop that starts here stays a loop and is not written out turn by\n"
      "// turn, so the shader builds much faster\n"
      "#define ZERO min(iFrame, 0)\n\n";
   if (generated.see_through)
   {
      text += "#define SCENE_HAS_GLASS\n";
   }
   if (!generated.shape_sizes.empty())
   {
      std::string sizes;
      for (const auto& size : generated.shape_sizes)
      {
         sizes += (sizes.empty() ? "" : ", ") + size;
      }
      const auto count = std::to_string(generated.shape_sizes.size());
      text +=
         "// for features of these sizes (mm) the looks ask how the shape bends around a point\n"
         "#define SHAPE_SIZE_COUNT " +
         count + "\nconst float SHAPE_SIZES[SHAPE_SIZE_COUNT] = float[SHAPE_SIZE_COUNT](" + sizes + ");\n";
   }
   text += generated.code;
   text += "\n";
   return text + embeddedText("shaders/shading.glsl", ShaderForm::Shadertoy) + "\n";
}

/// \brief the constants shaders/shadertoycamera.glsl and the renderer read.
std::string cameraText(const ShadertoyOptions& options, const ObjectBoundsMap* bounds)
{
   std::string text;
   auto ray_length = std::max(min_ray_length, ray_length_per_distance * options.camera_distance);
   if (bounds != nullptr)
   {
      // far enough for the farthest object from wherever the mouse turns the camera
      ray_length = std::max(ray_length, options.camera_distance + farthestCorner(*bounds, options.camera_target));
   }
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
   return text;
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
   options.lens_radius_mm = camera.lens_radius_mm;
   options.focus_mm = camera.focus_mm;
}

std::string exportShadertoy(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds)
{
   const auto animated = animation::moves(scene);
   const auto follows_clock = geartrain::hasClock(scene);
   auto text = sceneText(scene, library, options, bounds, Tab::Image) + cameraText(options, bounds);
   std::string main_image = "\n" + embeddedText("shaders/shadertoycamera.glsl") + "\n" + embeddedText("shaders/shadertoyrays.glsl");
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
   text = withLoopsKept(text);
   return (text.size() > longest_browser_shader) ? withoutLayout(text) : text;
}

std::filesystem::path imageTabPath(const std::filesystem::path& buffer_path)
{
   auto name = buffer_path.stem();
   name += "_image";
   name += buffer_path.extension();
   return buffer_path.parent_path() / name;
}

std::optional<PathTracedShadertoy>
exportPathTracedShadertoy(const Scene& scene, const NodeLibrary& library, const ShadertoyOptions& options, const ObjectBoundsMap* bounds)
{
   if (scene.picture.water.enabled)
   {
      return std::nullopt;
   }
   auto text = sceneText(scene, library, options, bounds, Tab::BufferA) + cameraText(options, bounds);
   text += "const float LENS_RADIUS = " + floatText(options.lens_radius_mm) + ";\n";
   text += "const float FOCUS = " + floatText((options.focus_mm > 0.0f) ? options.focus_mm : options.camera_distance) + ";\n\n";
   text += embeddedText("shaders/shadertoypathsurface.glsl") + "\n";
   text += embeddedText("shaders/pathtrace.glsl", ShaderForm::Shadertoy) + "\n";
   text += embeddedText("shaders/shadertoycamera.glsl") + "\n";
   auto main_image = embeddedText("shaders/shadertoypath.glsl");
   const std::string place = "PLACE_SCENE";
   main_image.replace(main_image.find(place), place.size(), animation::moves(scene) ? "animateScene(0.0);" : "");
   text = withLoopsKept(text + main_image);

   std::string image = made_with;
   image += "// Paste this into the Image tab and set its iChannel0 to Buffer A, which holds the light found so far.\n\n";
   image += "const float EXPOSURE = " + floatText(scene.picture.exposure) + ";\n";
   image += "const float VIGNETTE = " + floatText(scene.picture.vignette) + ";\n\n";
   const auto shading = embeddedText("shaders/shading.glsl", ShaderForm::Shadertoy);
   const auto display = shading.find("vec3 toDisplay(vec3 linear)\n{");
   const std::string function_end = "\n}\n";
   image += shading.substr(display, shading.find(function_end, display) + function_end.size() - display) + "\n";
   image += embeddedText("shaders/shadertoypathimage.glsl");
   return PathTracedShadertoy{(text.size() > longest_browser_shader) ? withoutLayout(text) : text, image};
}
