#include "editor/defaultscene.h"

#include <string_view>

namespace
{
void setValue(NodeInstance& instance, const NodeType& type, std::string_view parameter, const glm::vec3& value)
{
   const int index = type.parameterIndex(parameter);
   if ((index >= 0) && (static_cast<std::size_t>(index) < instance.values.size()))
   {
      instance.values[static_cast<std::size_t>(index)] = value;
   }
}

// Adds a shape, or nothing when the library lacks the primitive or the operation.
SceneObject* addShape(
   Scene& scene,
   const NodeLibrary& library,
   int parent_id,
   std::string_view primitive_id,
   std::string_view operation_id,
   const char* name,
   const glm::vec3& position
)
{
   const NodeType* primitive = library.find(primitive_id);
   const NodeType* operation = library.find(operation_id);
   if ((primitive == nullptr) || (operation == nullptr))
   {
      return nullptr;
   }
   SceneObject shape = scene.makeShape(*primitive, *operation);
   shape.name = name;
   shape.transform.position = position;
   const int id = scene.insert(std::move(shape), parent_id, static_cast<int>(scene.find(parent_id)->children.size()));
   return scene.find(id);
}
}  // namespace

Scene makeDefaultScene(const NodeLibrary& library)
{
   Scene scene;
   const NodeType* union_sharp = library.find("union");
   if (union_sharp == nullptr)
   {
      return scene;
   }
   const int root_id = scene.root().id;

   // A rounded block with a smoothly cut hole: the base of the scene plus a Subtract with a fillet.
   const int block_id = scene.insert(scene.makeGroup("Drilled block", *union_sharp), root_id, 0);
   if (SceneObject* block = addShape(scene, library, block_id, "chamfer_box", "union", "Block", {0.0f, 0.0f, 0.0f}))
   {
      const NodeType& type = *library.find("chamfer_box");
      setValue(block->shape, type, "width", {40.0f, 0.0f, 0.0f});
      setValue(block->shape, type, "box_length", {30.0f, 0.0f, 0.0f});
      setValue(block->shape, type, "height", {20.0f, 0.0f, 0.0f});
      setValue(block->shape, type, "fillet", {2.0f, 0.0f, 0.0f});
      block->material = {basicMaterial(library, {0.86f, 0.55f, 0.24f}, 0.45f, 0.0f)};
   }
   if (SceneObject* hole = addShape(scene, library, block_id, "cylinder", "subtract_smooth", "Hole", {0.0f, 0.0f, -10.0f}))
   {
      const NodeType& type = *library.find("cylinder");
      setValue(hole->shape, type, "radius", {8.0f, 0.0f, 0.0f});
      setValue(hole->shape, type, "height", {40.0f, 0.0f, 0.0f});
      setValue(hole->operation, *library.find("subtract_smooth"), "radius", {1.5f, 0.0f, 0.0f});
   }

   // A twisted column next to it: a box with a Twist modifier on its stack.
   if (SceneObject* column = addShape(scene, library, root_id, "chamfer_box", "union", "Twisted column", {40.0f, 0.0f, 0.0f}))
   {
      const NodeType& type = *library.find("chamfer_box");
      setValue(column->shape, type, "width", {10.0f, 0.0f, 0.0f});
      setValue(column->shape, type, "box_length", {10.0f, 0.0f, 0.0f});
      setValue(column->shape, type, "height", {40.0f, 0.0f, 0.0f});
      setValue(column->shape, type, "fillet", {1.0f, 0.0f, 0.0f});
      column->material = {basicMaterial(library, {0.30f, 0.55f, 0.90f}, 0.45f, 0.0f)};
      if (const NodeType* twist = library.find("twist"))
      {
         NodeInstance modifier = NodeInstance::fromType(*twist);
         setValue(modifier, *twist, "height", {40.0f, 0.0f, 0.0f});
         column->modifiers.push_back(std::move(modifier));
      }
   }

   // A sphere blended smoothly onto the block.
   if (SceneObject* ball = addShape(scene, library, root_id, "sphere", "union_smooth", "Ball", {-24.0f, 0.0f, 20.0f}))
   {
      setValue(ball->shape, *library.find("sphere"), "radius", {9.0f, 0.0f, 0.0f});
      setValue(ball->operation, *library.find("union_smooth"), "radius", {4.0f, 0.0f, 0.0f});
      ball->material = {basicMaterial(library, {0.40f, 0.78f, 0.50f}, 0.25f, 0.6f)};
   }
   return scene;
}
