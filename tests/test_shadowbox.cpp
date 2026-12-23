#include "check.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadowbox.h"

namespace
{
// half the depth of a silhouette's extrusion around its plane
float halfDepth(const SceneObject& shape, const NodeLibrary& library)
{
   const NodeType* extrude = library.find("extrude");
   return 0.5f * shape.modifiers.front().values[static_cast<std::size_t>(extrude->parameterIndex("height"))].x;
}
}  // namespace

TEST_CASE(shadowBoxExtrusionsReachThroughTheOtherSilhouettes)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   std::string error;
   auto made = shadowbox::make(scene, library, shadowbox::defaultSilhouettes(), error);
   CHECK(made.has_value());
   if (!made)
   {
      return;
   }
   const int id = scene.insert(std::move(*made), 0, 0);

   // the front silhouette grows to 90 mm high: after fitting, the side and top extrusions still cover it, so the
   // intersection is not cut off where nobody drew a cut
   SceneObject* group = scene.find(id);
   for (auto& point : shadowbox::silhouette(*group, shadowbox::View::Front)->shape.points)
   {
      point.y *= 2.0f;
   }
   shadowbox::fitDepths(*group, library);
   const SceneObject& top = *shadowbox::silhouette(*group, shadowbox::View::Top);
   CHECK(top.transform.position.z - halfDepth(top, library) <= 0.0f);
   CHECK(top.transform.position.z + halfDepth(top, library) >= 90.0f);
   // the side silhouette (y from -14 to 14) is drawn as the Left view shows it, so it is mirrored in its own plane,
   // and the front extrusion along Y still covers it
   const SceneObject& front = *shadowbox::silhouette(*group, shadowbox::View::Front);
   CHECK(front.transform.position.y - halfDepth(front, library) <= -14.0f);
   CHECK(front.transform.position.y + halfDepth(front, library) >= 14.0f);

   // it is an ordinary group in the file and is recognised again after loading
   const auto json = sceneToJson(scene, library);
   CHECK(checkSceneJson(json, library).empty());
   Scene loaded;
   CHECK(sceneFromJson(json, library, loaded, error));
   CHECK(shadowbox::isShadowBox(*loaded.find(id)));
}
