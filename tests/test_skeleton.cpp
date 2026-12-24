#include <cmath>

#include "check.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/skeleton.h"

namespace
{
constexpr auto tolerance = 1e-4f;

bool near(float a, float b)
{
   return std::abs(a - b) < tolerance;
}
}  // namespace

TEST_CASE(skeletonDistanceIsTheBallsAndTheirLinks)
{
   // a root ball of radius 10 at the origin, a child of radius 5 at z = 40, and a second child of radius 10 at x = 30
   const std::vector<SkeletonBall> balls = {{{0, 0, 0}, 10, -1}, {{0, 0, 40}, 5, 0}, {{30, 0, 0}, 10, 0}};
   CHECK(near(skeleton::distance(balls, 0.0f, {0, 0, -15}), 5.0f));                // below the root ball
   CHECK(near(skeleton::distance(balls, 0.0f, {0, 0, 50}), 5.0f));                 // above the tip ball
   CHECK(near(skeleton::distance(balls, 0.0f, {15, 25, 0}), 15.0f));               // beside the even link: a capsule
   CHECK(near(skeleton::distance(balls, 0.0f, {15, 0, 0}), -10.0f));               // inside the capsule
   CHECK(skeleton::distance(balls, 0.0f, {0, 6, 20}) < 0.0f);                      // inside the tapered link
   CHECK(skeleton::distance(balls, 0.0f, {0, 9, 38}) > 0.0f);                      // outside near its thin end
   CHECK(skeleton::distance(balls, 4.0f, {0, 0, -15}) <= 5.0f);                    // blending only adds material
   CHECK(near(skeleton::distance({{{5, 0, 0}, 3, -1}}, 0.0f, {5, 0, 10}), 7.0f));  // a lone ball
}

TEST_CASE(skeletonDeleteReconnectsChildren)
{
   // 0 root, 1 and 2 hang from 0, 3 hangs from 1
   std::vector<SkeletonBall> balls = {{{0, 0, 0}, 10, -1}, {{0, 0, 20}, 8, 0}, {{20, 0, 0}, 8, 0}, {{0, 0, 40}, 6, 1}};
   CHECK(skeleton::removeBall(balls, 1));
   CHECK(balls.size() == 3);
   CHECK(balls[2].position.z == 40.0f);
   CHECK(balls[2].parent == 0);  // the grandchild now hangs from the root

   // removing the root makes its first child the new root and hangs the others from it
   CHECK(skeleton::removeBall(balls, 0));
   CHECK((balls[0].parent == -1) && (balls[0].position.x == 20.0f));
   CHECK(balls[1].parent == 0);
   CHECK(skeleton::removeBall(balls, 1));
   CHECK(!skeleton::removeBall(balls, 0));  // the last ball stays
}

TEST_CASE(skeletonIsSavedAndEditedWithoutRecompiling)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto* type = library.find("skeleton");
   CHECK(type != nullptr);
   if (type == nullptr)
   {
      return;
   }
   Scene scene;
   auto object = scene.makeShape(*type, *library.findOperation(BooleanMode::Union, "sharp"));
   CHECK(object.shape.balls.size() == 2);  // a new skeleton starts as two balls
   const int id = scene.insert(object, 0, 0);
   auto& balls = scene.find(id)->shape.balls;
   CHECK(skeleton::addChild(balls, 1, {12, 0, 50}, 5) == 2);

   const auto json = sceneToJson(scene, library);
   CHECK(checkSceneJson(json, library).empty());
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(json, library, loaded, error));
   CHECK(loaded.find(id)->shape.balls == balls);

   // growing, moving and removing balls changes values only, so the viewport keeps its compiled shader
   const auto before = generateSceneCode(scene, library, ParameterBinding::Live);
   balls[2].position.x = 20.0f;
   skeleton::addChild(balls, 0, {-20, 0, 0}, 6);
   skeleton::removeBall(balls, 1);
   const auto after = generateSceneCode(scene, library, ParameterBinding::Live);
   CHECK(after.code == before.code);
   CHECK(after.parameters != before.parameters);
   CHECK(generateSceneCode(scene, library, ParameterBinding::Baked).errors.empty());
}

TEST_CASE(skeletonJointKeepsItsRadius)
{
   // a root ball of radius 10 with four limbs; on the side away from all of them the surface is the ball itself, so
   // the blend must not swell it, however many links meet there
   const std::vector<SkeletonBall> balls = {
      {{0, 0, 0}, 10, -1}, {{0, 0, 30}, 6, 0}, {{25, 0, 10}, 6, 0}, {{-25, 0, 10}, 6, 0}, {{0, 25, 10}, 6, 0}
   };
   // (before, four links swelled it by 1.2 mm)
   CHECK(std::abs(skeleton::distance(balls, 4.0f, {0, 0, -10})) < 0.05f);
   CHECK(std::abs(skeleton::distance(balls, 4.0f, {0, -10, 0})) < 0.05f);
   // the crease between two limbs is still filled
   const glm::vec3 crease{10.0f, 0.0f, 14.0f};
   CHECK(skeleton::distance(balls, 4.0f, crease) < skeleton::distance(balls, 0.0f, crease) - 0.3f);
}

TEST_CASE(skeletonRadiusDragFollowsTheMouse)
{
   // a hand ball of 2 mm with a radius of 16 pixels on the screen
   constexpr float radius = 2.0f;
   constexpr float shown = 16.0f;
   // pressed on its ring and dragged out to 40 pixels from the centre: the ring ends under the cursor
   CHECK(near(skeleton::draggedRadius(radius, shown, 16.0f, 40.0f), 5.0f));
   // pressed near the centre and dragged 50 pixels outward: the ring moves 50 pixels too, not ten times as far
   CHECK(near(skeleton::draggedRadius(radius, shown, 5.0f, 55.0f), radius * (shown + 50.0f) / shown));
   // dragged inward past the centre: the ball gets as small as allowed, never negative
   CHECK(near(skeleton::draggedRadius(radius, shown, 16.0f, 0.0f), skeleton::min_radius));
}
