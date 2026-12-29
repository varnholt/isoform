#include "core/scatter.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>

namespace
{
constexpr float smallest_size = 0.01f;
constexpr std::size_t smallest_patch = 8;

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
}  // namespace

namespace scatter
{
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

int insertCopies(Scene& scene, const std::vector<Copy>& copies, const NodeType& operation)
{
   if (copies.empty())
   {
      return 0;
   }
   std::string name;
   for (const auto& copy : copies)
   {
      const SceneObject* source = scene.find(copy.source_id);
      if ((source == nullptr) || (source->kind == SceneObject::Kind::Light))
      {
         return 0;
      }
      name = name.empty() ? source->name : name;
   }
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
         patch_group.children.push_back(std::move(object));
      }
      group.children.push_back(std::move(patch_group));
   }
   return scene.insert(std::move(group), 0, static_cast<int>(scene.root().children.size()));
}
}  // namespace scatter
