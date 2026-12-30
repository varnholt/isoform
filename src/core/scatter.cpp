#include "core/scatter.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <map>
#include <string>
#include <utility>

namespace
{
constexpr float smallest_size = 0.01f;
constexpr float smallest_area = 0.001f;
constexpr std::size_t smallest_patch = 8;
constexpr float smallest_patch_mm = 0.1f;
// of the smooth random pattern below: up to the first value the ground is bare, from the second on it is full
constexpr float bare_below = 0.45f;
constexpr float full_above = 0.75f;
const glm::vec2 pattern_turn(0.8f, 0.6f);  // cosine and sine: patches do not line up with the axes

/// \brief a random number 0..1 for a corner of the pattern, from integers so every system makes the same one.
float cornerValue(const glm::ivec2& corner, int seed)
{
   constexpr int use = 4;  // the modifier takes four other random numbers from the same cell
   glm::uvec3 v = glm::uvec3(glm::ivec3(corner, seed * 8 + use)) * 1664525u + 1013904223u;
   v.x += v.y * v.z;
   v.y += v.z * v.x;
   v.z += v.x * v.y;
   v ^= v >> 16u;
   v.x += v.y * v.z;
   return static_cast<float>(v.x >> 8u) / 16777216.0f;
}

/// \brief splits copies into patches of neighbours: halves them across their longer side until they are few enough.
void splitIntoPatches(std::vector<scatter::Copy> copies, std::size_t patch_size, std::vector<std::vector<scatter::Copy>>& patches)
{
   if (copies.size() <= patch_size)
   {
      patches.push_back(std::move(copies));
      return;
   }
   glm::vec3 low(copies.front().world[3]);
   glm::vec3 high = low;
   for (const auto& copy : copies)
   {
      low = glm::min(low, glm::vec3(copy.world[3]));
      high = glm::max(high, glm::vec3(copy.world[3]));
   }
   const int axis = ((high.x - low.x) >= (high.y - low.y)) ? 0 : 1;
   std::ranges::stable_sort(copies, {}, [axis](const scatter::Copy& copy) { return copy.world[3][axis]; });
   const auto middle = copies.begin() + static_cast<std::ptrdiff_t>(copies.size() / 2);
   splitIntoPatches({copies.begin(), middle}, patch_size, patches);
   splitIntoPatches({middle, copies.end()}, patch_size, patches);
}
// the same change of colour as tintedColor() in shaders/copies.glsl
glm::vec3 tinted(const glm::vec3& color, const scatter::Copy& copy)
{
   const glm::vec3 grey(1.0f / std::sqrt(3.0f));
   const float c = std::cos(copy.hue_turn);
   const glm::vec3 turned = color * c + glm::cross(grey, color) * std::sin(copy.hue_turn) + grey * glm::dot(grey, color) * (1.0f - c);
   return glm::clamp(turned * (1.0f + copy.brighter), 0.0f, 1.0f);
}

void tintMaterials(SceneObject& object, const scatter::Copy& copy, const NodeLibrary& library)
{
   for (auto& layer : object.material)
   {
      const NodeType* type = library.find(layer.look.type_id);
      const auto count = (type != nullptr) ? std::min(type->parameters.size(), layer.look.values.size()) : 0;
      for (std::size_t i = 0; i < count; ++i)
      {
         if (type->parameters[i].unit == ParameterUnit::Color)
         {
            layer.look.values[i] = tinted(layer.look.values[i], copy);
         }
      }
   }
   for (auto& child : object.children)
   {
      tintMaterials(child, copy, library);
   }
}

bool canBeCopied(const Scene& scene, const std::vector<scatter::Copy>& copies)
{
   return !copies.empty() && std::ranges::all_of(
                                copies,
                                [&](const scatter::Copy& copy)
                                {
                                   const SceneObject* source = scene.find(copy.source_id);
                                   return (source != nullptr) && (source->kind != SceneObject::Kind::Light);
                                }
                             );
}
}  // namespace

namespace scatter
{
float Area::share(const glm::vec2& at) const
{
   const glm::vec2 inside = 0.5f * size - glm::abs(at - center);
   float inwards = std::min(inside.x, inside.y);
   if (shape == AreaShape::Circle)
   {
      inwards = (1.0f - glm::length(2.0f * (at - center) / size)) * 0.5f * std::min(size.x, size.y);
   }
   if (inwards <= 0.0f)
   {
      return 0.0f;
   }
   return (soft_edge_mm > 0.0f) ? glm::smoothstep(0.0f, soft_edge_mm, inwards) : 1.0f;
}

void clamp(Settings& settings)
{
   settings.count = std::clamp(settings.count, 1, max_copies);
   settings.density = std::max(settings.density, 0.0f);
   settings.min_size = std::max(settings.min_size, smallest_size);
   settings.max_size = std::max(settings.max_size, settings.min_size);
   settings.turn_degrees = std::clamp(settings.turn_degrees, 0.0f, 360.0f);
   settings.tilt_degrees = std::clamp(settings.tilt_degrees, 0.0f, 180.0f);
   settings.max_slope_degrees = std::clamp(settings.max_slope_degrees, 0.0f, 90.0f);
   settings.spacing = std::max(settings.spacing, 0.0f);
   settings.area.size = glm::max(settings.area.size, glm::vec2(smallest_area));
   settings.area.soft_edge_mm = std::max(settings.area.soft_edge_mm, 0.0f);
   settings.brightness_variation = std::clamp(settings.brightness_variation, 0.0f, 1.0f);
   settings.hue_variation_degrees = std::clamp(settings.hue_variation_degrees, 0.0f, 180.0f);
   settings.disorder = std::clamp(settings.disorder, 0.0f, 1.0f);
   settings.ground_points = std::clamp(settings.ground_points, 2, HeightGrid::max_points);
   settings.patches = std::clamp(settings.patches, 0.0f, 1.0f);
   settings.patch_size = std::max(settings.patch_size, smallest_patch_mm);
}

Random::Random(int seed) : _numbers(static_cast<std::uint32_t>(seed))
{
}

float Random::between(float low, float high)
{
   // not std::uniform_real_distribution, whose numbers differ between compilers
   constexpr double range = 4294967296.0;
   return low + (high - low) * static_cast<float>(static_cast<double>(_numbers()) / range);
}

float patchShare(const glm::vec2& from_middle, const Settings& settings)
{
   if (settings.patches <= 0.0f)
   {
      return 1.0f;
   }
   const glm::vec2 at =
      glm::vec2(
         pattern_turn.x * from_middle.x + pattern_turn.y * from_middle.y, pattern_turn.x * from_middle.y - pattern_turn.y * from_middle.x
      ) /
      settings.patch_size;
   const glm::vec2 cell = glm::floor(at);
   const glm::vec2 f = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), at - cell);
   const auto corner = [&](int x, int y) { return cornerValue(glm::ivec2(cell) + glm::ivec2(x, y), settings.seed); };
   const float value = glm::mix(glm::mix(corner(0, 0), corner(1, 0), f.x), glm::mix(corner(0, 1), corner(1, 1), f.x), f.y);
   return glm::mix(1.0f, glm::smoothstep(bare_below, full_above, value), settings.patches);
}

float share(const glm::vec2& at, const Settings& settings)
{
   return settings.area.share(at) * patchShare(at - settings.area.center, settings);
}

float meanPatchShare(const Settings& settings)
{
   constexpr int side = 256;
   constexpr float least_share = 0.05f;  // an area smaller than a patch can lie in a gap
   float in_area = 0.0f;
   float in_patches = 0.0f;
   for (int i = 0; i < side * side; ++i)
   {
      const glm::vec2 place = (glm::vec2(i % side, i / side) + 0.5f) / static_cast<float>(side) - 0.5f;
      const glm::vec2 at = settings.area.center + place * settings.area.size;
      in_area += settings.area.share(at);
      in_patches += share(at, settings);
   }
   return (in_area > 0.0f) ? std::max(in_patches / in_area, least_share) : 1.0f;
}

int insertCopies(Scene& scene, const std::vector<Copy>& copies, const NodeType& operation, const NodeLibrary& library)
{
   if (!canBeCopied(scene, copies))
   {
      return 0;
   }
   const std::string name = scene.find(copies.front().source_id)->name;
   // as many patches as copies in each, which keeps the number of boxes to look at lowest
   const auto patch_size = std::max(smallest_patch, static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<float>(copies.size())))));
   std::vector<std::vector<Copy>> patches;
   splitIntoPatches(copies, patch_size, patches);

   SceneObject group = scene.makeGroup(name + " scattered", operation);
   std::map<int, int> numbers;
   for (const auto& patch : patches)
   {
      SceneObject patch_group = scene.makeGroup("Patch " + std::to_string(group.children.size() + 1), operation);
      for (const auto& copy : patch)
      {
         SceneObject object = scene.duplicate(copy.source_id);
         object.name = scene.find(copy.source_id)->name + " " + std::to_string(++numbers[copy.source_id]);
         object.visible = true;
         object.operation = NodeInstance::fromType(operation);
         object.transform = Transform::fromMatrix(copy.world);
         if ((copy.brighter != 0.0f) || (copy.hue_turn != 0.0f))
         {
            tintMaterials(object, copy, library);
         }
         patch_group.children.push_back(std::move(object));
      }
      group.children.push_back(std::move(patch_group));
   }
   return scene.insert(std::move(group), 0, static_cast<int>(scene.root().children.size()));
}

int insertField(Scene& scene, const Field& field, const Settings& settings, const NodeType& operation, const NodeLibrary& library)
{
   const NodeType* type = library.find(field_type);
   if ((type == nullptr) || !canBeCopied(scene, field.originals))
   {
      return 0;
   }
   SceneObject group = scene.makeGroup(scene.find(field.originals.front().source_id)->name + " field", operation);
   for (const auto& original : field.originals)
   {
      SceneObject object = scene.duplicate(original.source_id);
      object.name = scene.find(original.source_id)->name + " original";
      object.visible = true;
      object.operation = NodeInstance::fromType(operation);
      object.transform = Transform::fromMatrix(original.world);
      group.children.push_back(std::move(object));
   }
   auto modifier = NodeInstance::fromType(*type);
   const auto set = [&](const char* name, const glm::vec3& value)
   {
      if (const int index = type->parameterIndex(name); index >= 0)
      {
         modifier.values[static_cast<std::size_t>(index)] = value;
      }
   };
   const auto number = [&](const char* name, float value) { set(name, glm::vec3(value, 0.0f, 0.0f)); };
   number("density", field.density);
   number("area", (settings.area.shape == AreaShape::Circle) ? 1.0f : 0.0f);
   set("area_size", glm::vec3(settings.area.size, 0.0f));
   number("edge", settings.area.soft_edge_mm);
   set("size_range", glm::vec3(settings.min_size, settings.max_size, 0.0f));
   number("turn", settings.turn_degrees);
   number("tilt", settings.tilt_degrees);
   number("sink", settings.sink);
   number("disorder", settings.disorder);
   number("patches", settings.patches);
   number("patch_size", settings.patch_size);
   number("brightness", settings.brightness_variation);
   number("hue", settings.hue_variation_degrees);
   number("seed", static_cast<float>(settings.seed));
   number("follow_slope", settings.follow_slope ? 1.0f : 0.0f);
   set("room", glm::vec3(field.room, 0.0f));
   modifier.ground = field.ground;
   group.modifiers.push_back(std::move(modifier));
   group.transform.position = field.position;
   return scene.insert(std::move(group), 0, static_cast<int>(scene.root().children.size()));
}
}  // namespace scatter
