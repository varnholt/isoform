#include "cpusdf/cpuscene.h"
#include "cpusdf/cpunode.h"

#include "core/scenecodelists.h"

#include <glm/mat4x4.hpp>

#include <algorithm>
#include <cmath>

using glslcpu::CpuNode;

struct CpuObjectSdf::Object
{
   glm::mat4 to_local{1.0f};                            // parent space to this object's space
   float scale = 1.0f;                                  // the smallest scale: local distances times this are parent distances
   std::vector<std::unique_ptr<CpuNode>> modifiers_3d;  // bottom to top, the ones that work in 3D
   std::vector<std::unique_ptr<CpuNode>> modifiers_2d;  // bottom to top, below the lift
   std::unique_ptr<CpuNode> shape;                      // primitive, or profile under lift
   std::unique_ptr<CpuNode> lift;
   std::vector<std::unique_ptr<Object>> children;
   std::vector<std::unique_ptr<CpuNode>> operations;  // per child; the first is unused

   float profile(glm::vec2 p) const
   {
      std::vector<glm::vec2> levels(modifiers_2d.size() + 1);
      levels.back() = p;
      for (auto i = modifiers_2d.size(); i-- > 0;)
      {
         levels[i] = modifiers_2d[i]->warp2d(levels[i + 1]);
      }
      float d = shape->sdf2d(levels[0]);
      for (std::size_t i = 0; i < modifiers_2d.size(); ++i)
      {
         d = modifiers_2d[i]->adjust2d(d, levels[i + 1]);
      }
      return d;
   }

   float distance(const glm::vec3& parent_point) const
   {
      std::vector<glm::vec3> levels(modifiers_3d.size() + 1);
      levels.back() = glm::vec3(to_local * glm::vec4(parent_point, 1.0f));
      for (auto i = modifiers_3d.size(); i-- > 0;)
      {
         levels[i] = modifiers_3d[i]->warp(levels[i + 1]);
      }
      float d = 1e9f;
      if (lift)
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
      for (std::size_t i = 0; i < modifiers_3d.size(); ++i)
      {
         d = modifiers_3d[i]->adjust(d, levels[i + 1]);
      }
      return d * scale;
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

std::unique_ptr<Object> build(const SceneObject& source, const NodeLibrary& library, std::vector<std::string>& errors)
{
   auto object = std::make_unique<Object>();
   object->to_local = glm::inverse(source.transform.toParent());
   const auto scale = glm::abs(source.transform.scale);
   object->scale = std::min(scale.x, std::min(scale.y, scale.z));
   if (source.kind == SceneObject::Kind::Volume)
   {
      errors.push_back("sculpted volumes are not ported");
   }

   const NodeType* shape_type = (source.kind == SceneObject::Kind::Shape) ? library.find(source.shape.type_id) : nullptr;
   const bool profile = (shape_type != nullptr) && (shape_type->kind == NodeKind::Profile);
   bool below_lift = profile;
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
      if (type->parent_space || type->reads_pattern)
      {
         errors.push_back("modifier " + instance.type_id + " (parent space or pattern) is not ported");
      }
      auto node = instantiate(instance, library, errors);
      if (!node)
      {
         continue;
      }
      if (type->isLift())
      {
         object->lift = std::move(node);
         below_lift = false;
      }
      else if (below_lift)
      {
         object->modifiers_2d.push_back(std::move(node));
      }
      else
      {
         object->modifiers_3d.push_back(std::move(node));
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
   for (const auto& child : source.children)
   {
      if (!child.visible || (child.kind == SceneObject::Kind::Light))
      {
         continue;
      }
      object->operations.push_back(object->children.empty() ? nullptr : instantiate(child.operation, library, errors));
      object->children.push_back(build(child, library, errors));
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
   _root = build(*path.back(), library, _errors);
   // ancestors only place the object: fold their transforms into its own
   glm::mat4 world_to_parent(1.0f);
   float parent_scale = 1.0f;
   for (std::size_t i = 0; i + 1 < path.size(); ++i)
   {
      const auto& ancestor = *path[i];
      if (std::any_of(ancestor.modifiers.begin(), ancestor.modifiers.end(), [](const NodeInstance& m) { return m.enabled; }))
      {
         _errors.push_back("modifiers on ancestor " + ancestor.name + " are not ported");
      }
      world_to_parent = glm::inverse(ancestor.transform.toParent()) * world_to_parent;
      const auto scale = glm::abs(ancestor.transform.scale);
      parent_scale *= std::min(scale.x, std::min(scale.y, scale.z));
   }
   _root->to_local = _root->to_local * world_to_parent;
   _root->scale *= parent_scale;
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
