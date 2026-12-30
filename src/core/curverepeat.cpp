#include "core/curverepeat.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>

#include "core/curvetube.h"

namespace
{
constexpr float min_spacing_mm = 0.05f;
constexpr float fine_share = 0.1f;  // the smoothed path is sampled this share of the spacing apart

// the normal of the stroke point nearest to a place on the path
glm::vec3 normalNear(const glm::vec3& point, const std::vector<glm::vec3>& stroke, const std::vector<glm::vec3>& normals)
{
   if (normals.size() != stroke.size())
   {
      return glm::vec3(0.0f, 0.0f, 1.0f);
   }
   float nearest = std::numeric_limits<float>::max();
   glm::vec3 normal(0.0f, 0.0f, 1.0f);
   for (std::size_t i = 0; i < stroke.size(); ++i)
   {
      const float distance = glm::distance(point, stroke[i]);
      if ((distance < nearest) && (glm::length(normals[i]) > 0.0f))
      {
         nearest = distance;
         normal = glm::normalize(normals[i]);
      }
   }
   return normal;
}

// columns X along the stroke, Z the normal; when the stroke runs along the normal, any X across it
glm::mat3 frameAlong(const glm::vec3& tangent, const glm::vec3& normal)
{
   glm::vec3 x = tangent - normal * glm::dot(tangent, normal);
   if (glm::length(x) < 1e-4f)
   {
      x = glm::cross((std::abs(normal.z) < 0.9f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f), normal);
   }
   x = glm::normalize(x);
   return glm::mat3(x, glm::cross(normal, x), normal);
}
}  // namespace

namespace curverepeat
{
std::vector<Placement> placements(const std::vector<glm::vec3>& stroke, const std::vector<glm::vec3>& normals, const Settings& settings)
{
   const float spacing = std::max(settings.spacing, min_spacing_mm);
   const float first_scale = std::max(settings.scale, 0.01f);
   const float last_scale = std::max(first_scale * settings.end_scale, 0.01f);
   const std::vector<glm::vec3> path =
      curvetube::evenPath(stroke, fine_share * spacing * std::min(first_scale, last_scale), settings.smoothing);
   const float total = curvetube::pathLength(path);
   if ((path.size() < 2) || (total <= 0.0f))
   {
      return {};
   }

   // copies a scaled spacing apart, so shrinking copies stay as close as their size; too many for one stroke are
   // spread wider instead of leaving its end empty
   const auto scaleAt = [&](float position) { return glm::mix(first_scale, last_scale, position / total); };
   const auto positionsFor = [&](float apart)
   {
      std::vector<float> positions{0.0f};
      while ((positions.back() + apart * scaleAt(positions.back()) <= total) &&
             (positions.size() <= static_cast<std::size_t>(4 * max_copies)))
      {
         positions.push_back(positions.back() + apart * scaleAt(positions.back()));
      }
      return positions;
   };
   std::vector<float> positions = positionsFor(spacing);
   for (float apart = spacing; static_cast<int>(positions.size()) > max_copies;)
   {
      apart *= static_cast<float>(positions.size()) / static_cast<float>(max_copies);
      positions = positionsFor(apart);
   }
   const float step = std::min(spacing * std::min(first_scale, last_scale) * 0.5f, 0.5f * total);
   std::vector<float> ahead;
   std::vector<float> behind;
   for (const float position : positions)
   {
      ahead.push_back(std::min(position + step, total));
      behind.push_back(std::max(position - step, 0.0f));
   }
   const std::vector<glm::vec3> points = curvetube::pointsAt(path, positions);
   const std::vector<glm::vec3> after = curvetube::pointsAt(path, ahead);
   const std::vector<glm::vec3> before = curvetube::pointsAt(path, behind);

   std::vector<Placement> result;
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      const glm::vec3 normal = normalNear(points[i], stroke, normals);
      Placement placement;
      placement.position = points[i] + normal * settings.lift;
      placement.axes = settings.follow_curve ? frameAlong(after[i] - before[i], normal) : glm::mat3(1.0f);
      placement.scale = scaleAt(positions[i]);
      result.push_back(placement);
   }
   return result;
}

int repeat(Scene& scene, int source_id, const std::vector<Placement>& placements, const NodeType& operation)
{
   const SceneObject* source = scene.find(source_id);
   if ((source == nullptr) || (source->kind == SceneObject::Kind::Light) || placements.empty())
   {
      return 0;
   }
   // the part's own turn and size stay on top of each placement; its position is replaced by the placement's
   glm::mat4 own = scene.worldMatrix(source_id);
   own[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
   const std::string name = source->name;

   SceneObject group = scene.makeGroup(name + " along curve", operation);
   for (std::size_t i = 0; i < placements.size(); ++i)
   {
      const Placement& placement = placements[i];
      SceneObject copy = scene.duplicate(source_id);
      glm::mat4 world = glm::translate(glm::mat4(1.0f), placement.position) * glm::mat4(placement.axes);
      world = glm::scale(world, glm::vec3(placement.scale)) * own;
      copy.transform = Transform::fromMatrix(world);
      copy.drive = {};  // the curve places the copies now
      copy.visible = true;
      copy.name = name + " " + std::to_string(i + 1);
      group.children.push_back(std::move(copy));
   }
   const SceneObject& root = scene.root();
   return scene.insert(std::move(group), root.id, static_cast<int>(root.children.size()));
}
}  // namespace curverepeat
