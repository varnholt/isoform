#include "cpusdf/cpuscene.h"
#include "cpusdf/cpunode.h"
#include "core/voxelvolume.h"

#include "core/scenecodelists.h"

#include <glm/mat4x4.hpp>

#include <algorithm>
#include <cmath>

using glslcpu::CpuNode;

namespace
{
/// \brief one enabled modifier that changes the distance, with what its type says it does
struct Modifier
{
   std::unique_ptr<CpuNode> node;
   std::unique_ptr<CpuNode> pattern;  // the relief's pattern node, for modifiers that read one
   bool warps = false;
   bool adjusts = false;
};

/// \brief what texture() returns for a linear, clamp-to-edge 3D texture of the volume at texel coordinates
float textureLinear(const VoxelVolume& volume, const glm::vec3& coordinate)
{
   // the shader passes (coordinate + 0.5) / samples and the texture unit takes the texel back from that
   const glm::vec3 samples(volume.size);
   const glm::vec3 texel = ((coordinate + 0.5f) / samples) * samples - 0.5f;
   const glm::vec3 base = glm::floor(texel);
   // GPUs blend with 8 fractional bits, so the weights are rounded as the texture unit rounds them
   const glm::vec3 f = glm::round((texel - base) * 256.0f) / 256.0f;
   const glm::ivec3 i(base);
   float result = 0.0f;
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::ivec3 offset(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1);
      const float weight = (offset.x ? f.x : 1.0f - f.x) * (offset.y ? f.y : 1.0f - f.y) * (offset.z ? f.z : 1.0f - f.z);
      if (weight != 0.0f)
      {
         result += weight * volume.at(i + offset);
      }
   }
   return result;
}

/// \brief shaders/sampledvolume.glsl: trilinear far from the surface, cubic B-spline near it, the box distance outside
float sampledVolume(const VoxelVolume& volume, const glm::vec3& p)
{
   const glm::vec3 samples(volume.size);
   const float cell = volume.cell_size;
   const glm::vec3 last = volume.origin + (samples - 1.0f) * cell;
   const glm::vec3 q = glm::clamp(p, volume.origin, last);
   const glm::vec3 coord = (q - volume.origin) / cell;
   float d = textureLinear(volume, coord);
   const float near_surface = 1.0f - glm::smoothstep(1.5f * cell, 2.5f * cell, std::abs(d));
   if (near_surface > 0.0f)
   {
      const glm::vec3 i = glm::floor(coord);
      const glm::vec3 f = coord - i;
      const glm::vec3 f2 = f * f;
      const glm::vec3 f3 = f2 * f;
      const glm::vec3 w0 = (1.0f - 3.0f * f + 3.0f * f2 - f3) / 6.0f;
      const glm::vec3 w1 = (4.0f - 6.0f * f2 + 3.0f * f3) / 6.0f;
      const glm::vec3 w2 = (1.0f + 3.0f * f + 3.0f * f2 - 3.0f * f3) / 6.0f;
      const glm::vec3 w3 = f3 / 6.0f;
      const glm::vec3 g0 = w0 + w1;
      const glm::vec3 g1 = w2 + w3;
      // the shader's texture coordinates t = (texel + 0.5) / samples, read back as texels
      const glm::vec3 t0 = i - 1.0f + w1 / g0;
      const glm::vec3 t1 = i + 1.0f + w3 / g1;
      const auto at = [&](float x, float y, float z) { return textureLinear(volume, glm::vec3(x, y, z)); };
      const float c000 = at(t0.x, t0.y, t0.z);
      const float c100 = at(t1.x, t0.y, t0.z);
      const float c010 = at(t0.x, t1.y, t0.z);
      const float c110 = at(t1.x, t1.y, t0.z);
      const float c001 = at(t0.x, t0.y, t1.z);
      const float c101 = at(t1.x, t0.y, t1.z);
      const float c011 = at(t0.x, t1.y, t1.z);
      const float c111 = at(t1.x, t1.y, t1.z);
      const float z0 = g0.y * (g0.x * c000 + g1.x * c100) + g1.y * (g0.x * c010 + g1.x * c110);
      const float z1 = g0.y * (g0.x * c001 + g1.x * c101) + g1.y * (g0.x * c011 + g1.x * c111);
      d = glm::mix(d, g0.z * z0 + g1.z * z1, near_surface);
   }
   return d + glm::length(p - q);
}

/// \brief SceneCodeBuilder::warpChain: levels[count] is the top point, levels[0] what the shape sees
template <typename Point, typename Warp>
std::vector<Point> warpChain(const std::vector<Modifier>& modifiers, const Point& top, Warp warp)
{
   std::vector<Point> levels(modifiers.size() + 1);
   levels.back() = top;
   for (auto i = modifiers.size(); i-- > 0;)
   {
      levels[i] = modifiers[i].warps ? warp(*modifiers[i].node, levels[i + 1]) : levels[i + 1];
   }
   return levels;
}

/// \brief SceneCodeBuilder::adjustChain for 3D adjusts, reliefs included
float adjustChain(const std::vector<Modifier>& modifiers, const std::vector<glm::vec3>& levels, float d)
{
   for (std::size_t i = 0; i < modifiers.size(); ++i)
   {
      const auto& modifier = modifiers[i];
      if (!modifier.adjusts)
      {
         continue;
      }
      if (modifier.pattern)
      {
         float height = 0.0f;
         if (modifier.node->near_(d))
         {
            height = glm::clamp(modifier.pattern->pattern(glslcpu::SurfaceInfo{levels[i + 1], levels[i + 1], glm::vec3(0.0f)}), 0.0f, 1.0f);
         }
         d = modifier.node->adjust(d, levels[i + 1], height);
      }
      else
      {
         d = modifier.node->adjust(d, levels[i + 1]);
      }
   }
   return d;
}
}  // namespace

struct CpuObjectSdf::Object
{
   glm::vec3 side{1.0f};                  // parent-space modifiers see side * p (mirrors keep the object's own side)
   std::vector<Modifier> parent_modifiers;
   glm::mat4 to_local{1.0f};              // parent space to this object's space
   float scale = 1.0f;                    // the smallest scale: local distances times this are parent distances
   std::vector<Modifier> modifiers_3d;    // bottom to top, the ones that work in 3D
   std::vector<Modifier> modifiers_2d;    // bottom to top, below the lift
   std::unique_ptr<CpuNode> shape;        // primitive, or profile under lift
   std::unique_ptr<CpuNode> lift;
   std::shared_ptr<const VoxelVolume> volume;
   std::vector<std::unique_ptr<Object>> children;
   std::vector<std::unique_ptr<CpuNode>> operations;  // per child; the first is unused

   float profile(glm::vec2 p) const
   {
      const auto levels = warpChain(modifiers_2d, p, [](CpuNode& node, glm::vec2 q) { return node.warp2d(q); });
      float d = shape->sdf2d(levels[0]);
      for (std::size_t i = 0; i < modifiers_2d.size(); ++i)
      {
         if (modifiers_2d[i].adjusts)
         {
            d = modifiers_2d[i].node->adjust2d(d, levels[i + 1]);
         }
      }
      return d;
   }

   float distance(const glm::vec3& parent_point) const
   {
      const auto warp3d = [](CpuNode& node, glm::vec3 q) { return node.warp(q); };
      glm::vec3 p = parent_point;
      std::vector<glm::vec3> parent_levels;
      if (!parent_modifiers.empty())
      {
         parent_levels = warpChain(parent_modifiers, side * p, warp3d);
         p = side * parent_levels[0];
      }
      const auto levels = warpChain(modifiers_3d, glm::vec3(to_local * glm::vec4(p, 1.0f)), warp3d);
      float d = 1e9f;
      if (volume)
      {
         d = sampledVolume(*volume, levels[0]);
      }
      else if (lift)
      {
         d = lift->lift(levels[0]);
      }
      else if (shape)
      {
         d = shape->sdf(levels[0]);
      }
      else if (!children.empty())
      {
         d = children.front()->distance(levels[0]);
         for (std::size_t i = 1; i < children.size(); ++i)
         {
            d = operations[i]->combine(d, children[i]->distance(levels[0]));
         }
      }
      d = adjustChain(modifiers_3d, levels, d);
      d *= scale;
      return adjustChain(parent_modifiers, parent_levels, d);
   }
};

namespace
{
float valueNamed(const NodeInstance& instance, const NodeType& type, const char* name)
{
   const auto index = type.parameterIndex(name);
   return ((index >= 0) && (static_cast<std::size_t>(index) < instance.values.size())) ? instance.values[index].x : 0.0f;
}

/// \brief packs the node's point, text or ball list into its SOURCE as the shader reads them (core/scenecodelists.h),
/// at rest, and puts where each starts into the list parameter's value. Point and text lists take the live layout for
/// its grid of pieces: then a point reads only the pieces near it.
void packLists(const NodeInstance& instance, const NodeType* type, CpuNode& node, std::vector<glm::vec3>& values)
{
   for (std::size_t i = 0; (type != nullptr) && (i < type->parameters.size()); ++i)
   {
      const auto parameter_type = type->parameters[i].type;
      std::size_t first = 0;
      if (parameter_type == ParameterType::Points)
      {
         first = scenecode::packPointList(node.SOURCE, instance.points, true);
      }
      else if (parameter_type == ParameterType::Text)
      {
         const auto alignment = static_cast<int>(std::lround(valueNamed(instance, *type, "align")));
         first = scenecode::packTextList(node.SOURCE, instance.text, valueNamed(instance, *type, "spacing"), alignment, true);
      }
      else if (parameter_type == ParameterType::Balls)
      {
         first = scenecode::packBallList(node.SOURCE, instance.balls, scenecode::BallListLayout::Links, false);
      }
      else
      {
         continue;
      }
      if (values.size() <= i)
      {
         values.resize(i + 1, glm::vec3(0.0f));
      }
      values[i].x = static_cast<float>(first);
   }
}

std::unique_ptr<CpuNode> instantiate(const NodeInstance& instance, const NodeLibrary& library, std::vector<std::string>& errors)
{
   auto node = glslcpu::makeCpuNode(instance.type_id);
   if (!node)
   {
      errors.push_back("no C++ version of node " + instance.type_id);
      return nullptr;
   }
   const auto* type = library.find(instance.type_id);
   // the values as the shader gets them (SceneCodeBuilder::parameterValue): angles in radians
   auto values = instance.values;
   packLists(instance, type, *node, values);
   for (std::size_t i = 0; (type != nullptr) && (i < values.size()) && (i < type->parameters.size()); ++i)
   {
      if (type->parameters[i].unit == ParameterUnit::Angle)
      {
         values[i] = glm::radians(values[i]);
      }
   }
   node->setValues(values.data(), values.size());
   return node;
}

using Object = CpuObjectSdf::Object;

/// \brief builds the object as SceneCodeBuilder::emitObject does; on the way to the target (path[depth] is this
/// object) only the branch towards it is kept, as generateObjectCode does with copies of the ancestors
std::unique_ptr<Object> build(
   const SceneObject& source,
   const std::vector<const SceneObject*>& path,
   std::size_t depth,
   const NodeLibrary& library,
   std::vector<std::string>& errors,
   float parent_scale,
   float& filter_tolerance
)
{
   auto object = std::make_unique<Object>();
   object->to_local = glm::inverse(source.transform.toParent());
   const auto scale = glm::abs(source.transform.scale);
   object->scale = std::min(scale.x, std::min(scale.y, scale.z));
   const float world_scale = parent_scale * object->scale;
   // the shader's side: step(0, position) * 2 - 1, so 0 counts as positive
   const auto& position = source.transform.position;
   object->side = glm::vec3(position.x < 0.0f ? -1.0f : 1.0f, position.y < 0.0f ? -1.0f : 1.0f, position.z < 0.0f ? -1.0f : 1.0f);
   if (source.kind == SceneObject::Kind::Volume)
   {
      object->volume = source.volume;
      if (!object->volume)
      {
         errors.push_back("sculpted volume " + source.name + " has no voxels");
      }
      else
      {
         // the texture unit blends with 8-bit weights: up to half a 1/256 step of a cell per axis
         filter_tolerance = std::max(filter_tolerance, 3.0f * object->volume->cell_size * world_scale / 512.0f);
      }
   }

   const NodeType* shape_type = (source.kind == SceneObject::Kind::Shape) ? library.find(source.shape.type_id) : nullptr;
   const bool profile = (shape_type != nullptr) && (shape_type->kind == NodeKind::Profile);
   bool lifted = false;
   for (const auto& instance : source.modifiers)
   {
      if (!instance.enabled)
      {
         continue;
      }
      const auto* type = library.find(instance.type_id);
      if (type == nullptr)
      {
         errors.push_back("unknown modifier " + instance.type_id);
         continue;
      }
      // modifiers that only lay out surface coordinates leave the distance alone
      if (!(type->has_warp || type->has_adjust || type->has_warp2d || type->has_adjust2d || type->has_lift))
      {
         continue;
      }
      Modifier modifier;
      modifier.node = instantiate(instance, library, errors);
      if (!modifier.node)
      {
         continue;
      }
      const bool below_lift = profile && !lifted;
      modifier.warps = below_lift ? type->has_warp2d : type->has_warp;
      modifier.adjusts = below_lift ? type->has_adjust2d : type->has_adjust;
      if (type->reads_pattern)
      {
         const NodeType* pattern_type = instance.pattern.empty() ? nullptr : library.find(instance.pattern.front().type_id);
         if (pattern_type == nullptr)
         {
            continue;  // the shader leaves a relief without a pattern out
         }
         if (pattern_type->reads_coordinates)
         {
            errors.push_back("pattern " + pattern_type->id + " reads surface coordinates, which are not ported");
         }
         modifier.pattern = instantiate(instance.pattern.front(), library, errors);
         if (!modifier.pattern)
         {
            continue;
         }
      }
      if (type->parent_space)
      {
         modifier.warps = type->has_warp;
         modifier.adjusts = type->has_adjust;
         object->parent_modifiers.push_back(std::move(modifier));
      }
      else if (below_lift && type->isLift())
      {
         object->lift = std::move(modifier.node);
         lifted = true;
      }
      else
      {
         (below_lift ? object->modifiers_2d : object->modifiers_3d).push_back(std::move(modifier));
      }
   }
   if (source.kind == SceneObject::Kind::Shape)
   {
      object->shape = instantiate(source.shape, library, errors);
      if (profile && !object->lift)
      {
         errors.push_back("profile " + source.shape.type_id + " has no lift");
      }
      if (object->lift && object->shape)
      {
         const Object* self = object.get();
         object->lift->profile_function = [self](glm::vec2 q) { return self->profile(q); };
      }
   }
   const bool on_path = (depth + 1 < path.size());
   for (const auto& child : source.children)
   {
      if (on_path ? (&child != path[depth + 1]) : (!child.visible || (child.kind == SceneObject::Kind::Light)))
      {
         continue;
      }
      object->operations.push_back(object->children.empty() ? nullptr : instantiate(child.operation, library, errors));
      object->children.push_back(build(child, path, depth + 1, library, errors, world_scale, filter_tolerance));
   }
   return object;
}
}  // namespace

CpuObjectSdf::CpuObjectSdf(const Scene& scene, const NodeLibrary& library, int object_id)
{
   const auto path = scene.pathTo(object_id);
   if (path.empty())
   {
      _errors.push_back("no object with id " + std::to_string(object_id));
      return;
   }
   _root = build(*path.front(), path, 0, library, _errors, 1.0f, _filter_tolerance);
}

CpuObjectSdf::~CpuObjectSdf() = default;

bool CpuObjectSdf::valid() const
{
   return _root && _errors.empty();
}

const std::vector<std::string>& CpuObjectSdf::errors() const
{
   return _errors;
}

float CpuObjectSdf::distance(const glm::vec3& world) const
{
   return _root ? _root->distance(world) : 1e9f;
}

float CpuObjectSdf::filterTolerance() const
{
   return _filter_tolerance;
}

std::function<float(glm::vec3)> localObjectDistance(const SceneObject& object, const NodeLibrary& library)
{
   struct Lone
   {
      Scene scene;
      std::unique_ptr<CpuObjectSdf> sdf;
   };
   auto lone = std::make_shared<Lone>();
   SceneObject copy = object;
   copy.id = lone->scene.nextId();
   copy.transform = Transform{};
   copy.operation = NodeInstance{};
   lone->scene.root().children = {copy};
   lone->sdf = std::make_unique<CpuObjectSdf>(lone->scene, library, copy.id);
   if (!lone->sdf->valid())
   {
      return {};
   }
   return [lone](glm::vec3 p) { return lone->sdf->distance(p); };
}
