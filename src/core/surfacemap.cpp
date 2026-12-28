#include "core/surfacemap.h"

#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <limits>

namespace
{
constexpr std::array<const char*, 8> mode_names =
   {"from_shape", "planar", "box", "cylinder", "sphere", "along_curve", "along_skeleton_limb", "box_by_surface"};
constexpr float smallest_size_mm = 0.01f;

glm::vec3 valueOf(const NodeType& type, const NodeInstance& map, const char* name)
{
   const int index = type.parameterIndex(name);
   return ((index >= 0) && (static_cast<std::size_t>(index) < map.values.size())) ? map.values[static_cast<std::size_t>(index)]
                                                                                  : glm::vec3(0.0f);
}

void setValue(const NodeType& type, NodeInstance& map, const char* name, const glm::vec3& value)
{
   const int index = type.parameterIndex(name);
   if ((index >= 0) && (static_cast<std::size_t>(index) < map.values.size()))
   {
      map.values[static_cast<std::size_t>(index)] = value;
   }
}
}  // namespace

namespace surfacemap
{
const char* modeName(Mode mode)
{
   return mode_names.at(static_cast<std::size_t>(mode));
}

std::optional<Mode> modeFromName(const std::string& name)
{
   for (std::size_t i = 0; i < mode_names.size(); ++i)
   {
      if (name == mode_names[i])
      {
         return static_cast<Mode>(i);
      }
   }
   return std::nullopt;
}

bool usesGizmo(Mode mode)
{
   return (mode != Mode::FromShape) && (mode != Mode::AlongSkeletonLimb);
}

Mode modeOf(const NodeType& type, const NodeInstance& map)
{
   const int value = static_cast<int>(valueOf(type, map, "mode").x + 0.5f);
   return static_cast<Mode>(glm::clamp(value, 0, static_cast<int>(mode_names.size()) - 1));
}

bool placesSeamsByHand(const NodeType& type, const NodeInstance& map)
{
   return (modeOf(type, map) != Mode::FromShape) || (valueOf(type, map, "rotation").x != 0.0f) || (valueOf(type, map, "offset").x != 0.0f);
}

bool isSurfaceMap(const NodeType& type)
{
   return (type.kind == NodeKind::Modifier) && type.has_coordinates && (type.parameterIndex("gizmo_size") >= 0);
}

glm::mat4 gizmoMatrix(const NodeType& type, const NodeInstance& map)
{
   Transform gizmo;
   gizmo.position = valueOf(type, map, "gizmo_position");
   gizmo.rotation_degrees = valueOf(type, map, "gizmo_rotation");
   gizmo.scale = 0.5f * glm::max(valueOf(type, map, "gizmo_size"), glm::vec3(smallest_size_mm));
   return gizmo.toParent();
}

void setGizmoMatrix(const NodeType& type, NodeInstance& map, const glm::mat4& matrix)
{
   const Transform gizmo = Transform::fromMatrix(matrix);
   setValue(type, map, "gizmo_position", gizmo.position);
   setValue(type, map, "gizmo_rotation", gizmo.rotation_degrees);
   setValue(type, map, "gizmo_size", glm::max(2.0f * gizmo.scale, glm::vec3(smallest_size_mm)));
}

void fitGizmo(const NodeType& type, NodeInstance& map, const Bounds& shape_box)
{
   setValue(type, map, "gizmo_position", 0.5f * (shape_box.min + shape_box.max));
   setValue(type, map, "gizmo_rotation", glm::vec3(0.0f));
   setValue(type, map, "gizmo_size", glm::max(shape_box.max - shape_box.min, glm::vec3(smallest_size_mm)));
}

SurfacePartFix& partFix(NodeInstance& map, int part)
{
   for (auto& fix : map.part_fixes)
   {
      if (fix.part == part)
      {
         return fix;
      }
   }
   map.part_fixes.push_back(SurfacePartFix{.part = part});
   return map.part_fixes.back();
}

Bounds boxInObjectSpace(const Bounds& world_box, const glm::mat4& object_to_world)
{
   const glm::mat4 to_object = glm::inverse(object_to_world);
   Bounds box{glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest())};
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec3 world{
         ((corner & 1) != 0) ? world_box.max.x : world_box.min.x,
         ((corner & 2) != 0) ? world_box.max.y : world_box.min.y,
         ((corner & 4) != 0) ? world_box.max.z : world_box.min.z,
      };
      const glm::vec3 local = glm::vec3(to_object * glm::vec4(world, 1.0f));
      box.min = glm::min(box.min, local);
      box.max = glm::max(box.max, local);
   }
   return box;
}
}  // namespace surfacemap
