#include "core/shadowbox.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "core/outlinecurve.h"

namespace
{
constexpr int min_points = 3;
constexpr int max_points = 32;
constexpr float rotation_tolerance_degrees = 0.01f;
constexpr float sample_turn_radians = 0.1f;
constexpr float depth_margin_share = 0.2f;  // each extrusion reaches this share of the depth past the others, room to grow
constexpr float depth_margin_mm = 2.0f;

struct ViewSetup
{
   shadowbox::View view;
   const char* name;
   glm::vec3 rotation_degrees;  // the profile plane: the same rotations the editor's "Draw on" XZ, YZ and XY give
   int across;                  // world axis of the silhouette's first coordinate
   float across_sign;           // profile x = across_sign * world coordinate
   int up;                      // world axis of its second coordinate (profile y)
   int depth;                   // world axis the extrusion runs along
};

constexpr std::array<ViewSetup, 3> views = {{
   {shadowbox::View::Front, "Front silhouette", {90.0f, 0.0f, 0.0f}, 0, 1.0f, 2, 1},
   {shadowbox::View::Side, "Side silhouette", {90.0f, 0.0f, -90.0f}, 1, -1.0f, 2, 0},
   {shadowbox::View::Top, "Top silhouette", {0.0f, 0.0f, 0.0f}, 0, 1.0f, 1, 2},
}};

struct Range
{
   float low = std::numeric_limits<float>::max();
   float high = std::numeric_limits<float>::lowest();

   void add(float value)
   {
      low = std::min(low, value);
      high = std::max(high, value);
   }
   bool empty() const
   {
      return low > high;
   }
};

// the world extent of a silhouette shape along each axis, from points along its curve (smooth points bulge past
// their polygon)
std::array<Range, 3> worldRanges(const SceneObject& shape, const ViewSetup& setup)
{
   std::array<Range, 3> ranges;
   for (const auto& piece : outlinecurve::pieces(outlinecurve::flatten(shape.shape.points)))
   {
      for (const auto& point : outlinecurve::sample(piece, sample_turn_radians))
      {
         ranges[setup.across].add(setup.across_sign * point.x + shape.transform.position[setup.across]);
         ranges[setup.up].add(point.y + shape.transform.position[setup.up]);
      }
   }
   return ranges;
}

bool sameRotation(const glm::vec3& a, const glm::vec3& b)
{
   for (int axis = 0; axis < 3; ++axis)
   {
      // compare angles modulo a full turn
      const float difference = std::remainder(a[axis] - b[axis], 360.0f);
      if (std::abs(difference) > rotation_tolerance_degrees)
      {
         return false;
      }
   }
   return true;
}

NodeInstance* extrudeOf(SceneObject& shape)
{
   for (auto& modifier : shape.modifiers)
   {
      if (modifier.type_id == "extrude")
      {
         return &modifier;
      }
   }
   return nullptr;
}

void setValue(NodeInstance& instance, const NodeLibrary& library, const char* parameter, float value)
{
   const NodeType* type = library.find(instance.type_id);
   const int index = (type != nullptr) ? type->parameterIndex(parameter) : -1;
   if ((index >= 0) && (index < static_cast<int>(instance.values.size())))
   {
      instance.values[static_cast<std::size_t>(index)].x = value;
   }
}
}  // namespace

namespace shadowbox
{
Silhouettes defaultSilhouettes()
{
   Silhouettes silhouettes;
   silhouettes.front = {{-20, 0, 4}, {20, 0, 4}, {16, 30, -1}, {0, 45, -1}, {-16, 30, -1}};
   silhouettes.side = {{-14, 0, 4}, {14, 0, 4}, {12, 30, -1}, {0, 45, -1}, {-12, 30, -1}};
   silhouettes.top = {{-20, -14, 8}, {20, -14, 8}, {20, 14, 8}, {-20, 14, 8}};
   return silhouettes;
}

std::optional<SceneObject> make(Scene& scene, const NodeLibrary& library, const Silhouettes& silhouettes, std::string& error)
{
   const NodeType* outline = library.find("outline");
   const NodeType* extrude = library.find("extrude");
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   const NodeType* intersect = library.findOperation(BooleanMode::Intersect, "sharp");
   if ((outline == nullptr) || (extrude == nullptr) || (add == nullptr) || (intersect == nullptr))
   {
      error = "the node library lacks the outline profile, the extrude modifier or a sharp union or intersection";
      return std::nullopt;
   }
   const std::array<const std::vector<glm::vec3>*, 3> lists = {&silhouettes.front, &silhouettes.side, &silhouettes.top};
   for (std::size_t i = 0; i < views.size(); ++i)
   {
      const auto count = static_cast<int>(lists[i]->size());
      if ((count < min_points) || (count > max_points))
      {
         error = std::string(views[i].name) + " needs 3 to 32 points, has " + std::to_string(count);
         return std::nullopt;
      }
   }

   SceneObject group = scene.makeGroup("ShadowBox", *add);
   for (std::size_t i = 0; i < views.size(); ++i)
   {
      const ViewSetup& setup = views[i];
      SceneObject shape = scene.makeShape(*outline, (i == 0) ? *add : *intersect);
      shape.name = setup.name;
      shape.transform.rotation_degrees = setup.rotation_degrees;
      shape.shape.points.clear();
      for (const glm::vec3& point : *lists[i])
      {
         shape.shape.points.emplace_back(setup.across_sign * point.x, point.y, point.z);
      }
      NodeInstance lift = NodeInstance::fromType(*extrude);
      setValue(lift, library, "centred", 1.0f);
      shape.modifiers.push_back(std::move(lift));
      group.children.push_back(std::move(shape));
   }
   fitDepths(group, library);
   return group;
}

bool isShadowBox(const SceneObject& object)
{
   if ((object.kind != SceneObject::Kind::Group) || (object.children.size() != views.size()))
   {
      return false;
   }
   for (std::size_t i = 0; i < views.size(); ++i)
   {
      const SceneObject& child = object.children[i];
      const bool extruded = std::ranges::any_of(child.modifiers, [](const NodeInstance& m) { return m.type_id == "extrude"; });
      if ((child.kind != SceneObject::Kind::Shape) || (child.shape.type_id != "outline") || !extruded ||
          !sameRotation(child.transform.rotation_degrees, views[i].rotation_degrees))
      {
         return false;
      }
   }
   return true;
}

SceneObject* silhouette(SceneObject& object, View view)
{
   return isShadowBox(object) ? &object.children[static_cast<std::size_t>(view)] : nullptr;
}

void fitDepths(SceneObject& object, const NodeLibrary& library)
{
   if (!isShadowBox(object))
   {
      return;
   }
   std::array<std::array<Range, 3>, 3> ranges;
   for (std::size_t i = 0; i < views.size(); ++i)
   {
      ranges[i] = worldRanges(object.children[i], views[i]);
   }
   for (std::size_t i = 0; i < views.size(); ++i)
   {
      // the extrusion has to cover what the other two silhouettes reach along its depth axis
      const int axis = views[i].depth;
      Range depth;
      for (std::size_t other = 0; other < views.size(); ++other)
      {
         if ((other != i) && !ranges[other][axis].empty())
         {
            depth.add(ranges[other][axis].low);
            depth.add(ranges[other][axis].high);
         }
      }
      if (depth.empty())
      {
         continue;
      }
      SceneObject& child = object.children[i];
      NodeInstance* lift = extrudeOf(child);
      const float extent = depth.high - depth.low;
      const float margin = depth_margin_share * extent + depth_margin_mm;
      // the extrusion is centred on the profile plane, so the plane moves to the middle of the depth
      child.transform.position[axis] = 0.5f * (depth.low + depth.high);
      if (lift != nullptr)
      {
         setValue(*lift, library, "height", extent + 2.0f * margin);
         setValue(*lift, library, "centred", 1.0f);
      }
   }
}
}  // namespace shadowbox
