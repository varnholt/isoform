#include "core/firststeps.h"

#include <algorithm>
#include <functional>
#include <map>

namespace
{
using ObjectsById = std::map<int, const SceneObject*>;

void collect(const SceneObject& object, ObjectsById& objects)
{
   for (const SceneObject& child : object.children)
   {
      objects[child.id] = &child;
      collect(child, objects);
   }
}

ObjectsById objectsOf(const Scene& scene)
{
   ObjectsById objects;
   collect(scene.root(), objects);
   return objects;
}

bool isCut(const SceneObject& object, const NodeLibrary& library)
{
   const NodeType* operation = library.find(object.operation.type_id);
   return (object.kind != SceneObject::Kind::Light) && (operation != nullptr) && (operation->mode == BooleanMode::Subtract);
}

/// \brief what makes two materials different to the user: the look and its values.
bool sameMaterial(const SceneObject& a, const SceneObject& b)
{
   if (a.material.size() != b.material.size())
   {
      return false;
   }
   for (std::size_t i = 0; i < a.material.size(); ++i)
   {
      if ((a.material[i].look.type_id != b.material[i].look.type_id) || (a.material[i].look.values != b.material[i].look.values))
      {
         return false;
      }
   }
   return true;
}
}  // namespace

bool firststeps::isDone(Step step, const Scene& before, const Scene& now, const NodeLibrary& library)
{
   const ObjectsById old_objects = objectsOf(before);
   const ObjectsById objects = objectsOf(now);
   const auto any_new = [&](const std::function<bool(const SceneObject&)>& fits)
   { return std::ranges::any_of(objects, [&](const auto& entry) { return !old_objects.contains(entry.first) && fits(*entry.second); }); };
   const auto any_changed = [&](const std::function<bool(const SceneObject&, const SceneObject&)>& differs)
   {
      return std::ranges::any_of(
         objects,
         [&](const auto& entry)
         {
            const auto old = old_objects.find(entry.first);
            return (old != old_objects.end()) && differs(*old->second, *entry.second);
         }
      );
   };
   switch (step)
   {
      case Step::AddBox:
         return any_new([](const SceneObject& object) { return object.kind == SceneObject::Kind::Shape; });
      case Step::Resize:
         return any_changed([](const SceneObject& a, const SceneObject& b) { return a.shape.values != b.shape.values; });
      case Step::CutHole:
         return any_new([&](const SceneObject& object) { return isCut(object, library); }) ||
                any_changed([&](const SceneObject& a, const SceneObject& b) { return !isCut(a, library) && isCut(b, library); });
      case Step::Move:
         return any_changed([](const SceneObject& a, const SceneObject& b) { return a.transform.position != b.transform.position; });
      case Step::Material:
         return any_changed([](const SceneObject& a, const SceneObject& b) { return !sameMaterial(a, b); });
      case Step::Light:
         return any_new([](const SceneObject& object) { return object.kind == SceneObject::Kind::Light; }) ||
                (now.picture.sky.enabled && !before.picture.sky.enabled);
      case Step::Export:
         return false;
   }
   return false;
}
