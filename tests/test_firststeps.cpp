#include "check.h"
#include "core/firststeps.h"

TEST_CASE(theGuideNoticesEachStepAndOnlyThatStep)
{
   using firststeps::Step;
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   const auto done = [&](Step step, const Scene& before) { return firststeps::isDone(step, before, scene, library); };

   Scene before = scene;
   const int box = scene.insert(scene.makeShape(*library.find("box"), *library.find("union")), scene.root().id, 0);
   CHECK(done(Step::AddBox, before));
   CHECK(!done(Step::CutHole, before));

   before = scene;
   scene.find(box)->shape.values[0].x += 5.0f;
   CHECK(done(Step::Resize, before));
   CHECK(!done(Step::Move, before));

   before = scene;
   scene.insert(scene.makeShape(*library.find("cylinder"), *library.find("subtract")), scene.root().id, 1);
   CHECK(done(Step::CutHole, before));
   CHECK(!done(Step::Resize, before));

   before = scene;
   scene.find(box)->transform.position.x += 5.0f;
   CHECK(done(Step::Move, before));

   before = scene;
   CHECK(!done(Step::Light, before));
   scene.picture.sky.enabled = true;
   CHECK(done(Step::Light, before));
}
