#include <cmath>
#include <numbers>

#include "check.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/skeleton.h"
#include "core/skeletonsurface.h"

namespace
{
constexpr auto tolerance = 1e-4f;

bool near(float a, float b)
{
   return std::abs(a - b) < tolerance;
}
}  // namespace

TEST_CASE(shortLinksGiveBackEveryLinkOfASkeleton)
{
   // a chain, a branch, a small ball inside its parent that a link still leaves from, and a large one round its parent
   const std::vector<SkeletonBall> balls = {
      {{0, 0, 0}, 10, -1},
      {{0, 0, 30}, 8, 0},
      {{0, 0, 60}, 5, 1},
      {{20, 0, 40}, 4, 1},
      {{0, 1, 60}, 2, 2},
      {{0, 30, 60}, 3, 4},
      {{20, 1, 40}, 9, 3}
   };
   const auto links = skeleton::links(balls);
   const auto rows = skeleton::shortLinks(balls);
   CHECK(rows.size() == links.size() + 1);  // the ball inside its parent has no link of its own
   for (std::size_t i = 0; i < links.size(); ++i)
   {
      const auto& from = rows[static_cast<std::size_t>(rows[i].from)];
      CHECK((from.position == links[i].a) && (from.radius == links[i].ra));
      CHECK((rows[i].position == links[i].b) && (rows[i].radius == links[i].rb));
      CHECK((rows[i].first_child == links[i].first_child) && (rows[i].child_count == links[i].child_count));
   }
}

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

TEST_CASE(skeletonSurfaceRowsWidenWhereALimbBlendsIntoTheBody)
{
   // a body of radius 20 with a head on top and two arms of radius 6 out to the sides; blended with radius 16
   const std::vector<SkeletonBall> balls = {
      {{0, 0, 0}, 20, -1}, {{0, 0, 40}, 15, 0}, {{30, 0, 0}, 6, 0}, {{80, 0, 0}, 6, 2}, {{-30, 0, 0}, 6, 0}, {{-80, 0, 0}, 6, 4}
   };
   const float blend = 16.0f;
   // out on the arm nothing blends: the plain row
   const glm::vec3 out = {70, -6, 0};
   CHECK(std::abs(skeleton::surfaceCoordinates(balls, out, blend).ring - skeleton::surfaceCoordinates(balls, out).ring) < 0.01f);
   // next to the body the fillet widens the row, and every point of that row agrees on its length
   const glm::vec3 front = {24, -6, 0};
   const auto blended = skeleton::surfaceCoordinates(balls, front, blend);
   CHECK(blended.ring > skeleton::surfaceCoordinates(balls, front).ring + 1.0f);
   CHECK(std::abs(blended.ring - skeleton::surfaceCoordinates(balls, {24, 0, 6}, blend).ring) < 0.01f);
}

TEST_CASE(skeletonSurfaceRowsRunRoundALimbFromItsStart)
{
   // one straight limb of radius 10 from z = 0 to z = 50: its rows start at the bottom pole and end at the top one
   const std::vector<SkeletonBall> balls = {{{0, 0, 0}, 10, -1}, {{0, 0, 50}, 10, 0}};
   const float cap = 0.5f * std::numbers::pi_v<float> * 10.0f;  // pole to the cap's rim, over the surface
   const auto side = skeleton::surfaceCoordinates(balls, {0, -10, 25});
   CHECK(side.part == 0);
   CHECK(std::abs(side.along - (cap + 25.0f)) < 0.5f);
   CHECK(std::abs(side.part_length - (2.0f * cap + 50.0f)) < 0.5f);
   CHECK(std::abs(side.ring - (2.0f * std::numbers::pi_v<float> * 10.0f)) < 0.5f);
   CHECK(skeleton::surfaceCoordinates(balls, {0, 0, -10}).along < 0.5f);  // the magic ring at the start
}

TEST_CASE(skeletonSurfaceMirrorsLeftAndRightLimbs)
{
   // a body ball with an arm on each side: each arm starts at its hand and runs round the same way seen from outside
   const std::vector<SkeletonBall> balls = {
      {{0, 0, 0}, 20, -1}, {{-15, 0, 10}, 8, 0}, {{-45, 0, 0}, 7, 1}, {{15, 0, 10}, 8, 0}, {{45, 0, 0}, 7, 3}
   };
   const glm::vec3 left{-32.0f, -6.0f, 9.0f};
   const auto on_left = skeleton::surfaceCoordinates(balls, left);
   const auto on_right = skeleton::surfaceCoordinates(balls, {-left.x, left.y, left.z});
   CHECK(on_left.part != on_right.part);
   CHECK(on_left.part != skeleton::surfaceCoordinates(balls, {0, -20, 0}).part);  // the arm is a part of its own
   CHECK(near(on_left.along, on_right.along));
   CHECK(near(on_left.around, on_right.around));
   const glm::vec3 hand_tip = balls[2].position + 7.0f * glm::normalize(balls[2].position - balls[1].position);
   CHECK(skeleton::surfaceCoordinates(balls, hand_tip).along < 0.5f);  // it starts at the hand
}

TEST_CASE(skeletonSurfacePartRunsOnPastTwoBallsAtTheSamePlace)
{
   // a ball placed twice at the same spot (a doubled click) must not end the part there: the straight limb carries on
   const std::vector<SkeletonBall> balls = {
      {{0, 0, 0}, 10, -1}, {{0, 0, 30}, 10, 0}, {{0, 0, 30}, 10, 1}, {{0, 0, 60}, 8, 2}, {{25, 0, 35}, 5, 2}
   };
   const int start = skeleton::surfaceCoordinates(balls, {0, -10, 10}).part;
   CHECK(skeleton::surfaceCoordinates(balls, {0, -8, 50}).part == start);
   CHECK(skeleton::surfaceCoordinates(balls, {22, -5, 34}).part != start);
}
