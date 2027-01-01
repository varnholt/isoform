#include "check.h"
#include "core/scenechange.h"

TEST_CASE(theGuideNoticesEachChangeAndOnlyThatChange)
{
   using scenechange::Change;
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   const auto done = [&](Change change, const Scene& before) { return scenechange::happened(change, before, scene, library); };

   Scene before = scene;
   const int box = scene.insert(scene.makeShape(*library.find("box"), *library.find("union")), scene.root().id, 0);
   CHECK(done(Change::NewShape, before));
   CHECK(!done(Change::Cut, before));

   before = scene;
   scene.find(box)->shape.values[0].x += 5.0f;
   CHECK(done(Change::Resized, before));
   CHECK(!done(Change::Moved, before));

   before = scene;
   scene.insert(scene.makeShape(*library.find("cylinder"), *library.find("subtract")), scene.root().id, 1);
   CHECK(done(Change::Cut, before));
   CHECK(!done(Change::Resized, before));

   before = scene;
   scene.find(box)->transform.position.x += 5.0f;
   CHECK(done(Change::Moved, before));

   before = scene;
   CHECK(!done(Change::Light, before));
   scene.picture.sky.enabled = true;
   CHECK(done(Change::Light, before));
}
