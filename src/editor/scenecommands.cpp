#include "editor/scenecommands.h"

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <map>
#include <string>

#include "gpu/imageassets.h"

namespace scenecommands
{
namespace
{
const char* const sharp_blend = "sharp";
// Objects reach this far from their origins at most, as far as the bounds search is concerned. A larger
// box makes the coarse search cells larger, and modifiers that shrink distances (Twist, Bend) then read as
// surface far away from the object.
constexpr float search_margin_mm = 300.0f;
constexpr float reference_image_width_mm = 300.0f;
constexpr float reference_image_offset_mm = 50.0f;
constexpr float reference_image_depth_mm = 0.1f;

void collectOrigins(const Scene& scene, const SceneObject& group, Bounds& box)
{
   for (const auto& child : group.children)
   {
      if (!child.visible)
      {
         continue;
      }
      const auto transform = scene.worldMatrix(child.id);
      const glm::vec3 origin(transform[3]);
      box.min = glm::min(box.min, origin);
      box.max = glm::max(box.max, origin);
      for (const auto& point : child.shape.points)
      {
         const glm::vec3 world(transform * glm::vec4(point.x, point.y, 0.0f, 1.0f));
         box.min = glm::min(box.min, world);
         box.max = glm::max(box.max, world);
      }
      collectOrigins(scene, child, box);
   }
}

// Hides everything that is neither the object, inside it, nor one of the groups holding it.
// Returns true when the object is in this subtree.
bool hideAllBut(SceneObject& group, int id)
{
   bool found = false;
   for (auto& child : group.children)
   {
      if ((child.id == id) || ((child.kind == SceneObject::Kind::Group) && hideAllBut(child, id)))
      {
         found = true;
         continue;
      }
      child.visible = false;
   }
   return found;
}

const SceneObject* findParent(const SceneObject& group, int id)
{
   for (const auto& child : group.children)
   {
      if (child.id == id)
      {
         return &group;
      }
      if (const SceneObject* found = findParent(child, id))
      {
         return found;
      }
   }
   return nullptr;
}

// Values carry over between node types by parameter name, so switching a smooth subtract to a smooth
// intersect keeps its radius.
void copyValuesByName(const NodeType* from_type, const NodeInstance& from, const NodeType& to_type, NodeInstance& to)
{
   if (from_type == nullptr)
   {
      return;
   }
   for (std::size_t i = 0; i < to_type.parameters.size(); ++i)
   {
      const int source = from_type->parameterIndex(to_type.parameters[i].name);
      if ((source >= 0) && (static_cast<std::size_t>(source) < from.values.size()))
      {
         to.values[i] = clampToSpec(to_type.parameters[i], from.values[static_cast<std::size_t>(source)]);
      }
   }
}

// Where a new object goes: after the selected shape in its group, at the end of a selected group,
// or at the end of the scene.
std::pair<int, int> insertPlace(Document& document)
{
   Scene& scene = document.scene();
   const SceneObject* selected = scene.find(document.primary());
   if (selected == nullptr)
   {
      return {0, static_cast<int>(scene.root().children.size())};
   }
   if (selected->kind == SceneObject::Kind::Group)
   {
      return {selected->id, static_cast<int>(selected->children.size())};
   }
   const SceneObject* parent = parentOf(scene, selected->id);
   return {parent->id, indexInParent(scene, selected->id) + 1};
}

const NodeType* defaultOperation(const NodeLibrary& library, BooleanMode mode)
{
   const NodeType* operation = library.findOperation(mode, sharp_blend);
   if (operation == nullptr)
   {
      const auto available = library.operationsFor(mode);
      operation = available.empty() ? nullptr : available.front();
   }
   return operation;
}

void applyMaterialTo(
   SceneObject& object,
   const NodeLibrary& library,
   const NodeType& material,
   bool on_edges,
   const std::filesystem::path* image_path = nullptr
)
{
   for (SceneObject& child : object.children)
   {
      applyMaterialTo(child, library, material, on_edges, image_path);
   }
   if (object.kind != SceneObject::Kind::Shape)
   {
      return;
   }
   const NodeType* edges = library.find("edges");
   if (on_edges && !object.material.empty() && (edges != nullptr))
   {
      MaterialLayer layer;
      layer.look = NodeInstance::fromType(material);
      if (image_path != nullptr)
      {
         layer.image_path = *image_path;
      }
      layer.mask = NodeInstance::fromType(*edges);
      object.material.push_back(std::move(layer));
      return;
   }
   if (object.material.empty())
   {
      object.material.emplace_back();
   }
   object.material.front().look = NodeInstance::fromType(material);
   if (image_path != nullptr)
   {
      object.material.front().image_path = *image_path;
   }
}

bool setParameter(NodeInstance& instance, const NodeType& type, const std::string& name, const glm::vec3& value)
{
   const int index = type.parameterIndex(name);
   if ((index < 0) || (static_cast<std::size_t>(index) >= instance.values.size()))
   {
      return false;
   }
   instance.values[static_cast<std::size_t>(index)] = value;
   return true;
}

std::filesystem::path absoluteAssetPath(const std::filesystem::path& path)
{
   std::error_code error;
   const auto absolute = std::filesystem::absolute(path, error);
   return error ? path : absolute.lexically_normal();
}
}  // namespace

std::vector<int> topLevelSelection(const Document& document)
{
   // A selected object inside another selected group goes with that group already.
   const Scene& scene = document.scene();
   std::vector<int> ids;
   for (const int id : document.selection())
   {
      bool inside_selected = false;
      for (const SceneObject* parent = parentOf(scene, id); parent != nullptr; parent = parentOf(scene, parent->id))
      {
         inside_selected = inside_selected || document.isSelected(parent->id);
      }
      if (!inside_selected && (scene.find(id) != nullptr))
      {
         ids.push_back(id);
      }
   }
   return ids;
}
BooleanMode operationMode(const SceneObject& object, const NodeLibrary& library)
{
   const NodeType* operation = library.find(object.operation.type_id);
   return (operation == nullptr) ? BooleanMode::Union : operation->mode;
}

bool isBase(const Scene& scene, int id)
{
   const SceneObject* parent = parentOf(scene, id);
   if (parent == nullptr)
   {
      return false;
   }
   const auto first_visible = std::ranges::find_if(parent->children, [](const SceneObject& child) { return child.visible; });
   if (first_visible != parent->children.end())
   {
      return first_visible->id == id;
   }
   return !parent->children.empty() && (parent->children.front().id == id);
}

void setOperation(SceneObject& object, const NodeLibrary& library, const NodeType& operation)
{
   NodeInstance replacement = NodeInstance::fromType(operation);
   copyValuesByName(library.find(object.operation.type_id), object.operation, operation, replacement);
   object.operation = std::move(replacement);
}

void setOperationMode(SceneObject& object, const NodeLibrary& library, BooleanMode mode)
{
   const NodeType* current = library.find(object.operation.type_id);
   const std::string blend = (current != nullptr) ? current->blend : std::string(sharp_blend);
   const NodeType* target = library.findOperation(mode, blend);
   if (target == nullptr)
   {
      target = defaultOperation(library, mode);
   }
   if (target == nullptr)
   {
      return;
   }
   NodeInstance replacement = NodeInstance::fromType(*target);
   copyValuesByName(current, object.operation, *target, replacement);
   object.operation = std::move(replacement);
}

BooleanMode nextMode(BooleanMode mode)
{
   switch (mode)
   {
      case BooleanMode::Union:
         return BooleanMode::Subtract;
      case BooleanMode::Subtract:
         return BooleanMode::Intersect;
      case BooleanMode::Intersect:
         return BooleanMode::Union;
   }
   return BooleanMode::Union;
}

const SceneObject* parentOf(const Scene& scene, int id)
{
   return findParent(scene.root(), id);
}

int indexInParent(const Scene& scene, int id)
{
   const SceneObject* parent = parentOf(scene, id);
   if (parent == nullptr)
   {
      return -1;
   }
   const auto it = std::ranges::find(parent->children, id, &SceneObject::id);
   return static_cast<int>(it - parent->children.begin());
}

glm::mat4 parentWorldMatrix(const Scene& scene, int id)
{
   const SceneObject* parent = parentOf(scene, id);
   if ((parent == nullptr) || (parent->id == scene.root().id))
   {
      return glm::mat4(1.0f);
   }
   return scene.worldMatrix(parent->id);
}

Transform decompose(const glm::mat4& matrix)
{
   Transform transform;
   transform.position = glm::vec3(matrix[3]);
   glm::mat3 rotation(matrix);
   for (int axis = 0; axis < 3; ++axis)
   {
      transform.scale[axis] = glm::length(rotation[axis]);
      if (transform.scale[axis] > 0.0f)
      {
         rotation[axis] /= transform.scale[axis];
      }
   }
   // Transform applies X, then Y, then Z, so the rotation is Rz * Ry * Rx.
   float z = 0.0f;
   float y = 0.0f;
   float x = 0.0f;
   glm::extractEulerAngleZYX(glm::mat4(rotation), z, y, x);
   transform.rotation_degrees = glm::degrees(glm::vec3(x, y, z));
   return transform;
}

void setWorldMatrix(Scene& scene, int id, const glm::mat4& world)
{
   SceneObject* object = scene.find(id);
   if (object == nullptr)
   {
      return;
   }
   object->transform = decompose(glm::inverse(parentWorldMatrix(scene, id)) * world);
}

int createShape(
   Document& document,
   const NodeLibrary& library,
   const NodeType& primitive,
   BooleanMode mode,
   const glm::vec3& world_position
)
{
   const NodeType* operation = defaultOperation(library, mode);
   if (operation == nullptr)
   {
      return 0;
   }
   Scene& scene = document.scene();
   const auto [parent_id, index] = insertPlace(document);
   SceneObject shape = scene.makeShape(primitive, *operation);
   const glm::mat4 to_parent = (parent_id == scene.root().id) ? glm::mat4(1.0f) : glm::inverse(scene.worldMatrix(parent_id));
   shape.transform.position = glm::vec3(to_parent * glm::vec4(world_position, 1.0f));
   const int id = scene.insert(std::move(shape), parent_id, index);
   document.select(id);
   document.touch();
   return id;
}

int createReferenceImage(
   Document& document,
   const NodeLibrary& library,
   const std::filesystem::path& image_path,
   const glm::vec3& focus,
   std::string& error
)
{
   ImageSize size;
   if (!imageSize(image_path, size, error))
   {
      return 0;
   }
   const NodeType* rectangle = library.find("rectangle");
   const NodeType* extrude = library.find("extrude");
   const NodeType* image = library.find("image");
   const NodeType* operation = defaultOperation(library, BooleanMode::Union);
   if ((rectangle == nullptr) || (extrude == nullptr) || (image == nullptr) || (operation == nullptr))
   {
      error = "the node library is missing Rectangle, Extrude, Image Texture, or Union";
      return 0;
   }
   Scene& scene = document.scene();
   SceneObject reference = scene.makeShape(*rectangle, *operation);
   const float width = reference_image_width_mm;
   const float height = width * static_cast<float>(size.height) / static_cast<float>(size.width);
   if (!setParameter(reference.shape, *rectangle, "size", glm::vec3(width, height, 0.0f)))
   {
      error = "the Rectangle profile has no size parameter";
      return 0;
   }
   NodeInstance lift = NodeInstance::fromType(*extrude);
   if (!setParameter(lift, *extrude, "height", glm::vec3(reference_image_depth_mm, 0.0f, 0.0f)) ||
       !setParameter(lift, *extrude, "centred", glm::vec3(1.0f, 0.0f, 0.0f)))
   {
      error = "the Extrude modifier is missing its height or centred parameter";
      return 0;
   }
   reference.name = "Reference Image";
   reference.transform.position = focus + glm::vec3(0.0f, reference_image_offset_mm, 0.0f);
   reference.transform.rotation_degrees.x = 90.0f;
   reference.modifiers.push_back(std::move(lift));
   MaterialLayer layer;
   layer.look = NodeInstance::fromType(*image);
   layer.image_path = absoluteAssetPath(image_path);
   setParameter(layer.look, *image, "uv_scale", glm::vec3(1.0f / width, 1.0f / height, 0.0f));
   setParameter(layer.look, *image, "uv_offset", glm::vec3(0.5f, 0.5f, 0.0f));
   reference.material.push_back(std::move(layer));
   const int id = scene.insert(std::move(reference), scene.root().id, static_cast<int>(scene.root().children.size()));
   document.select(id);
   document.touch();
   error.clear();
   return id;
}

int createGroup(Document& document, const NodeLibrary& library)
{
   const NodeType* operation = defaultOperation(library, BooleanMode::Union);
   if (operation == nullptr)
   {
      return 0;
   }
   Scene& scene = document.scene();
   const auto [parent_id, index] = insertPlace(document);
   const int id = scene.insert(scene.makeGroup("Group", *operation), parent_id, index);
   document.select(id);
   document.touch();
   return id;
}

void groupSelection(Document& document, const NodeLibrary& library)
{
   Scene& scene = document.scene();
   const SceneObject* primary_parent = parentOf(scene, document.primary());
   const NodeType* operation = defaultOperation(library, BooleanMode::Union);
   if ((primary_parent == nullptr) || (operation == nullptr))
   {
      return;
   }
   // Only siblings can share a group; they keep their order in it.
   std::vector<int> ids;
   for (const auto& child : primary_parent->children)
   {
      if (document.isSelected(child.id))
      {
         ids.push_back(child.id);
      }
   }
   const int group_id = scene.groupObjects(ids, *operation);
   SceneObject* group = scene.find(group_id);
   if ((group == nullptr) || group->children.empty())
   {
      return;
   }
   // The group takes over how its first member combined with the rest, so the model looks the same.
   group->operation = group->children.front().operation;
   group->children.front().operation = NodeInstance::fromType(*operation);
   document.select(group_id);
   document.touch();
}

void ungroupSelection(Document& document)
{
   Scene& scene = document.scene();
   std::vector<int> new_selection;
   for (const int id : topLevelSelection(document))
   {
      const SceneObject* group = scene.find(id);
      if ((group == nullptr) || (group->kind != SceneObject::Kind::Group))
      {
         continue;
      }
      const int parent_id = parentOf(scene, id)->id;
      const int index = indexInParent(scene, id);
      const NodeInstance group_operation = group->operation;
      std::vector<std::pair<int, glm::mat4>> children;
      for (const auto& child : group->children)
      {
         children.emplace_back(child.id, scene.worldMatrix(child.id));
      }
      for (std::size_t i = 0; i < children.size(); ++i)
      {
         scene.move(children[i].first, parent_id, index + static_cast<int>(i));
         setWorldMatrix(scene, children[i].first, children[i].second);
         new_selection.push_back(children[i].first);
      }
      if (!children.empty())
      {
         // The first child stands where the group stood, so it combines the way the group did.
         scene.find(children.front().first)->operation = group_operation;
      }
      scene.remove(id);
   }
   if (new_selection.empty())
   {
      return;
   }
   document.select(-1);
   for (const int id : new_selection)
   {
      document.toggleSelected(id);
   }
   document.touch();
}

void duplicateSelection(Document& document)
{
   Scene& scene = document.scene();
   std::vector<int> copies;
   for (const int id : topLevelSelection(document))
   {
      const SceneObject* parent = parentOf(scene, id);
      if (parent == nullptr)
      {
         continue;
      }
      const int parent_id = parent->id;
      SceneObject copy = scene.duplicate(id);
      copy.name += " copy";
      copies.push_back(scene.insert(std::move(copy), parent_id, indexInParent(scene, id) + 1));
   }
   if (copies.empty())
   {
      return;
   }
   document.select(-1);
   for (const int id : copies)
   {
      document.toggleSelected(id);
   }
   document.touch();
}

void deleteSelection(Document& document)
{
   const std::vector<int> ids = topLevelSelection(document);
   if (ids.empty())
   {
      return;
   }
   for (const int id : ids)
   {
      document.scene().remove(id);
   }
   document.select(-1);
   document.touch();
}

Bounds searchBox(const Scene& scene)
{
   Bounds box{glm::vec3(0.0f), glm::vec3(0.0f)};
   collectOrigins(scene, scene.root(), box);
   box.min -= glm::vec3(search_margin_mm);
   box.max += glm::vec3(search_margin_mm);
   return box;
}

Scene isolate(const Scene& scene, int id)
{
   Scene copy = scene;
   hideAllBut(copy.root(), id);
   return copy;
}

bool moveObject(Document& document, int id, int parent_id, int index)
{
   Scene& scene = document.scene();
   const SceneObject* old_parent = parentOf(scene, id);
   if ((old_parent == nullptr) || (scene.find(parent_id) == nullptr))
   {
      return false;
   }
   // Dropping an object right above or below itself leaves it where it is.
   const int old_index = indexInParent(scene, id);
   if ((old_parent->id == parent_id) && ((index == old_index) || (index == old_index + 1)))
   {
      return false;
   }
   const glm::mat4 world = scene.worldMatrix(id);
   if (!scene.move(id, parent_id, index))
   {
      return false;
   }
   setWorldMatrix(scene, id, world);
   document.touch();
   return true;
}

bool applyMaterial(Document& document, const NodeLibrary& library, int id, const NodeType& material, bool on_edges)
{
   SceneObject* object = document.scene().find(id);
   if ((object == nullptr) || (id == 0))
   {
      return false;
   }
   applyMaterialTo(*object, library, material, on_edges);
   document.touch();
   return true;
}

bool applyImageMaterial(
   Document& document,
   const NodeLibrary& library,
   int id,
   const std::filesystem::path& image_path,
   bool on_edges,
   std::string& error
)
{
   ImageSize size;
   if (!imageSize(image_path, size, error))
   {
      return false;
   }
   const NodeType* image = library.find("image");
   SceneObject* object = document.scene().find(id);
   if ((image == nullptr) || (object == nullptr) || (id == 0))
   {
      error = "cannot assign an image texture to this object";
      return false;
   }
   const auto path = absoluteAssetPath(image_path);
   applyMaterialTo(*object, library, *image, on_edges, &path);
   document.touch();
   error.clear();
   return true;
}
}  // namespace scenecommands
