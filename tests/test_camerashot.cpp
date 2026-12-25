#include "check.h"
#include "core/camerashot.h"

namespace
{
CameraKey keyAt(float time, float x, bool cut = false)
{
   CameraKey key;
   key.time = time;
   key.camera.eye = {x, 0.0f, 0.0f};
   key.cut = cut;
   return key;
}
}  // namespace

TEST_CASE(camera_moves_evenly_between_keys_and_holds_outside_them)
{
   const std::vector<CameraKey> keys{keyAt(1.0f, 10.0f), keyAt(3.0f, 30.0f)};
   CHECK(cameraAt(keys, 0.0f)->eye.x == 10.0f);
   CHECK(cameraAt(keys, 2.0f)->eye.x == 20.0f);
   CHECK(cameraAt(keys, 9.0f)->eye.x == 30.0f);
   CHECK(!cameraAt({}, 0.0f).has_value());
}

TEST_CASE(camera_does_not_travel_across_a_cut)
{
   const std::vector<CameraKey> keys{keyAt(0.0f, 10.0f), keyAt(2.0f, 90.0f, true)};
   CHECK(cameraAt(keys, 1.9f)->eye.x == 10.0f);
   CHECK(cameraAt(keys, 2.0f)->eye.x == 90.0f);
}
