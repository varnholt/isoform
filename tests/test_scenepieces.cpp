#include <set>

#include "check.h"
#include "core/nodelibrary.h"
#include "core/scenepieces.h"

namespace
{
std::set<int> visibleShapes(const SceneObject& group)
{
   std::set<int> ids;
   for (const auto& member : group.children)
   {
      if (member.visible && (member.kind == SceneObject::Kind::Group))
      {
         ids.merge(visibleShapes(member));
      }
      else if (member.visible)
      {
         ids.insert(member.id);
      }
   }
   return ids;
}
}  // namespace

// a floor and a group of two stones, then a hole cut into them all and a blended lump
TEST_CASE(aSceneFallsIntoPiecesThatKeepTheirCutsAndBlends)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   const auto add = [&](const char* operation, int group)
   {
      const auto place = static_cast<int>(scene.find(group)->children.size());
      return scene.insert(scene.makeShape(*library.find("sphere"), *library.find(operation)), group, place);
   };
   const int floor = add("union", 0);
   const int stones = scene.insert(scene.makeGroup("Stones", *library.find("union")), 0, 1);
   const int left = add("union", stones);
   const int right = add("union", stones);
   const int hole = add("subtract", 0);
   const int lump = add("union_smooth", 0);
   CHECK((scenepieces::separateAdditions(scene, library) == std::vector<int>{floor, left, right}));

   Scene piece = scene;
   scenepieces::keepOnly(piece, library, {right});
   CHECK((visibleShapes(piece.root()) == std::set<int>{right, hole, lump}));

   const Bounds near{glm::vec3(-10.0f), glm::vec3(10.0f)};
   const Bounds far{glm::vec3(100.0f), glm::vec3(110.0f)};
   const Bounds beside{glm::vec3(-1.0f, -1.0f, 11.0f), glm::vec3(1.0f, 1.0f, 12.0f)};
   ObjectBoundsMap boxes{{floor, far}, {left, far}, {right, near}, {hole, near}, {lump, beside}};
   Scene part = scene;
   scenepieces::hideOutside(part, library, boxes, near);
   // the lump lies outside, but its blend reaches in
   CHECK((visibleShapes(part.root()) == std::set<int>{right, hole, lump}));

   // a hole with nothing left to cut would turn solid
   boxes[right] = far;
   part = scene;
   scenepieces::hideOutside(part, library, boxes, near);
   CHECK((visibleShapes(part.root()) == std::set<int>{lump}));
}
