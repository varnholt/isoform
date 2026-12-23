#include <cmath>

#include <glm/geometric.hpp>

#include "check.h"
#include "core/curvetube.h"

TEST_CASE(curveTubeFollowsAJitteryStrokeAndTapers)
{
   // a hand-drawn stroke along X from 0 to 60 mm, wobbling half a millimetre up and down at every sample
   std::vector<glm::vec3> stroke;
   for (int i = 0; i <= 120; ++i)
   {
      stroke.emplace_back(0.5f * static_cast<float>(i), 0.0f, ((i % 2) == 0) ? 0.5f : -0.5f);
   }
   curvetube::Settings settings;
   settings.radius = 3.0f;
   settings.end_scale = 0.25f;
   const auto balls = curvetube::balls(stroke, settings);

   // one chain, each ball about its own radius from the next, so the thin end stays round
   CHECK(balls.size() >= 33);
   CHECK(balls.size() <= 42);
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      CHECK(balls[i].parent == static_cast<int>(i) - 1);
      if (i > 0)
      {
         CHECK(glm::distance(balls[i].position, balls[i - 1].position) <= 1.1f * balls[i - 1].radius);
      }
   }
   // it starts and ends where the stroke does, tapering from 3 mm to 0.75 mm
   CHECK(std::abs(balls.front().position.x) < 1e-3f);
   CHECK(std::abs(balls.back().position.x - 60.0f) < 1e-3f);
   CHECK(std::abs(balls.front().radius - 3.0f) < 1e-3f);
   CHECK(std::abs(balls.back().radius - 0.75f) < 1e-3f);
   // the wobble is smoothed out inside the stroke
   for (std::size_t i = 1; i + 1 < balls.size(); ++i)
   {
      CHECK(std::abs(balls[i].position.z) < 0.3f);
   }
   // a stroke too long for the ball limit gets its balls spread wider instead of being cut short
   const auto long_tube = curvetube::balls({{0, 0, 0}, {1000, 0, 0}}, settings);
   CHECK(static_cast<int>(long_tube.size()) <= max_skeleton_balls);
   CHECK(std::abs(long_tube.back().position.x - 1000.0f) < 1e-2f);
}
