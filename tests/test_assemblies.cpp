#include <functional>
#include <set>
#include <string>

#include "check.h"
#include "core/assemblies.h"
#include "core/nodelibrary.h"
#include "core/scene.h"

// The Create panel leaves out the parts of an assembly (@hidden); these checks make sure the assembly still brings
// every one of them, and that it drops into a scene that already has objects.

namespace
{
void collectShapeTypes(const SceneObject& object, std::set<std::string>& types)
{
   if (object.kind == SceneObject::Kind::Shape)
   {
      types.insert(object.shape.type_id);
   }
   for (const SceneObject& child : object.children)
   {
      collectShapeTypes(child, types);
   }
}

void collectIds(const SceneObject& object, std::multiset<int>& ids)
{
   ids.insert(object.id);
   for (const SceneObject& child : object.children)
   {
      collectIds(child, ids);
   }
}
}  // namespace

TEST_CASE(everyHiddenPrimitiveComesWithAnAssembly)
{
   NodeLibrary library;
   CHECK(library.loadEmbedded().empty());

   std::set<std::string> brought;
   for (const Assembly& assembly : assemblies::all())
   {
      std::string error;
      const auto group = assemblies::load(assembly, library, error);
      if (!group)
      {
         std::printf("  %s\n", error.c_str());
      }
      CHECK(group.has_value());
      if (group)
      {
         collectShapeTypes(*group, brought);
      }
   }
   for (const NodeType* type : library.ofKind(NodeKind::Primitive))
   {
      if (!type->replaced_by.empty())
      {
         CHECK(library.find(type->replaced_by) != nullptr);
         continue;
      }
      if (type->hidden && !brought.contains(type->id))
      {
         std::printf("  %s is hidden but no assembly creates it\n", type->id.c_str());
         CHECK(false);
      }
   }
}

TEST_CASE(assemblyInsertsWithFreshIds)
{
   NodeLibrary library;
   CHECK(library.loadEmbedded().empty());
   Scene scene;
   const NodeType* box = library.find("box");
   const auto operations = library.operationsFor(BooleanMode::Union);
   CHECK((box != nullptr) && !operations.empty());
   for (int i = 0; i < 3; ++i)
   {
      scene.insert(scene.makeShape(*box, *operations.front()), scene.root().id, i);
   }

   std::string error;
   auto deck = assemblies::load(assemblies::all().front(), library, error);
   CHECK(deck.has_value());
   const int id = scene.insert(std::move(*deck), scene.root().id, 3);
   CHECK(id != 0);

   std::multiset<int> ids;
   collectIds(scene.root(), ids);
   for (const int each : ids)
   {
      CHECK(ids.count(each) == 1);
   }
   CHECK(scene.find(id)->name == "Steam Deck");
}
