#include "core/shadergenerator.h"
#include "core/scenecodebuilder.h"

#include <algorithm>
#include <utility>

namespace
{
SceneObject withoutChildren(const SceneObject& object)
{
   SceneObject copy;
   copy.id = object.id;
   copy.name = object.name;
   copy.kind = object.kind;
   copy.visible = true;
   copy.shape = object.shape;
   copy.operation = object.operation;
   copy.modifiers = object.modifiers;
   copy.transform = object.transform;
   copy.material = object.material;
   copy.volume = object.volume;
   copy.sculpt_mask = object.sculpt_mask;
   copy.sculpt_paint = object.sculpt_paint;
   copy.light = object.light;
   return copy;
}
}  // namespace

using scenecode::SceneCodeBuilder;

namespace
{
/// \brief with no visible geometry there is nothing to cull: then the code is the same as for the viewport's empty grid.
const ObjectBoundsMap* usedBounds(const Scene& scene, const ObjectBoundsMap* bounds)
{
   const auto& children = scene.root().children;
   return std::any_of(children.begin(), children.end(), hasVisibleGeometry) ? bounds : nullptr;
}

GeneratedScene buildSceneCode(
   const Scene& scene,
   const NodeLibrary& library,
   ParameterBinding binding,
   const ObjectBoundsMap* bounds,
   GroupLayout groups,
   const KeptCode* kept,
   bool surface_check
)
{
   SceneCodeBuilder builder(library, binding, usedBounds(scene, bounds), groups);
   if ((kept != nullptr) && (groups == GroupLayout::Editing))
   {
      builder.keep(*kept);
   }
   if (surface_check)
   {
      builder.showSurfaceCheck();
   }
   return builder.build(scene);
}
}  // namespace

namespace
{
constexpr int most_unrolled_objects = 160;  // building the program for 200 objects written out took a minute, for 500 three

int visibleObjects(const SceneObject& object)
{
   int count = 1;
   for (const auto& child : object.children)
   {
      count += child.visible ? visibleObjects(child) : 0;
   }
   return count;
}
}  // namespace

GroupLayout oneOffLayout(const Scene& scene)
{
   return (visibleObjects(scene.root()) > most_unrolled_objects) ? GroupLayout::Tables : GroupLayout::Unrolled;
}

GeneratedScene generateSceneCode(
   const Scene& scene,
   const NodeLibrary& library,
   ParameterBinding binding,
   const ObjectBoundsMap* bounds,
   GroupLayout groups,
   const KeptCode* kept
)
{
   return buildSceneCode(scene, library, binding, bounds, groups, kept, false);
}

GeneratedScene generateSurfaceCheckCode(
   const Scene& scene,
   const NodeLibrary& library,
   const ObjectBoundsMap* bounds,
   GroupLayout groups,
   const KeptCode* kept
)
{
   return buildSceneCode(scene, library, ParameterBinding::Live, bounds, groups, kept, true);
}

GeneratedScene generateShadertoyCode(const Scene& scene, const NodeLibrary& library, const ObjectBoundsMap* bounds)
{
   const auto animated = animation::moves(scene);
   const auto* used_bounds = usedBounds(scene, bounds);
   const auto* animation = animated ? &scene.animation : nullptr;
   SceneCodeBuilder builder(library, ParameterBinding::Baked, used_bounds, GroupLayout::Unrolled, animation);
   builder.writeForShadertoy();
   auto result = builder.build(scene);
   if (builder.showsOneLook())
   {
      SceneCodeBuilder shorter(library, ParameterBinding::Baked, used_bounds, GroupLayout::Unrolled, animation);
      shorter.writeOneRecord();
      result = shorter.build(scene);
   }
   if (!animated)
   {
      return result;
   }
   for (const auto& track : scene.animation.tracks)
   {
      const SceneObject* object = scene.find(track.object_id);
      if ((object != nullptr) && (object->kind == SceneObject::Kind::Light))
      {
         result.warnings.push_back("light \"" + object->name + "\" stays where it is at the shown time: moving lights are not exported");
         break;
      }
   }
   return result;
}

namespace
{
/// the object with its subtree, inside copies of its ancestors that keep only the branch leading to it, so their
/// transforms and modifiers still place it in the world; as the only member it is the base, so its operation is unused
Scene sceneOfObject(const std::vector<const SceneObject*>& path)
{
   auto branch = *path.back();
   branch.visible = true;
   for (auto i = path.size() - 1; i-- > 0;)
   {
      auto ancestor = withoutChildren(*path[i]);
      ancestor.children.push_back(std::move(branch));
      branch = std::move(ancestor);
   }
   Scene single;
   single.root() = std::move(branch);
   return single;
}

GeneratedScene buildObjectCode(const Scene& scene, const NodeLibrary& library, int object_id, bool surface_check)
{
   const auto path = scene.pathTo(object_id);
   if (path.empty())
   {
      auto result = generateSceneCode(Scene(), library, ParameterBinding::Live);
      result.errors.push_back("no object with id " + std::to_string(object_id));
      return result;
   }
   return buildSceneCode(sceneOfObject(path), library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled, nullptr, surface_check);
}
}  // namespace

GeneratedScene generateObjectCode(const Scene& scene, const NodeLibrary& library, int object_id)
{
   return buildObjectCode(scene, library, object_id, false);
}

GeneratedScene generateObjectSurfaceCheckCode(const Scene& scene, const NodeLibrary& library, int object_id)
{
   return buildObjectCode(scene, library, object_id, true);
}
