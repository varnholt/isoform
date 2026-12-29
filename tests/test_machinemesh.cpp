#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "core/machinemesh.h"
#include "meshchecks.h"

namespace
{
struct Example
{
   std::string type;
   std::vector<float> values;
};

SceneObject machinePart(const Example& example)
{
   SceneObject part;
   part.shape.type_id = example.type;
   for (const float value : example.values)
   {
      part.shape.values.emplace_back(value);
   }
   return part;
}

std::vector<Example> examples()
{
   std::vector<Example> result{
      {"flange_bushing", {8, 12, 12, 18, 2}},
      {"flange_bushing", {8, 5, 3, 4, 5}},
      {"v_pulley", {60, 10, 10, 22, 20}},
      {"v_pulley", {30, 10, 8, 40, 5}},
      {"compression_spring", {12, 1.5f, 30, 6}},
      {"compression_spring", {8, 2, 5, 1}},
      {"spur_gear", {20, 1, 6, 5}},
      {"spur_gear", {8, 2, 4, 3}},
      {"spur_gear", {90, 0.5f, 3, 12}},
      {"knurled_knob", {20, 16, 36, 6}},
      {"knurled_knob", {40, 10, 13, 0}},
      {"pointer_knob", {24, 15, 6}},
      {"pointer_knob", {60, 12, 0}},
      {"pointer_knob", {10, 30, 6}}
   };
   for (int i = 0; i < 10; ++i)
   {
      result.push_back({"ball_bearing", {static_cast<float>(i), 0}});
      result.push_back({"ball_bearing", {static_cast<float>(i), 1}});
   }
   for (int i = 0; i < 5; ++i)
   {
      result.push_back({"shaft_collar", {static_cast<float>(i)}});
   }
   for (int i = 0; i < 12; ++i)
   {
      result.push_back({"push_button", {static_cast<float>(i % 4), static_cast<float>(i % 3), static_cast<float>(i / 4), 2}});
   }
   for (const float tilt : {-25.f, 0.f, 14.f, 25.f})
   {
      result.push_back({"toggle_switch", {6, tilt, 2}});
   }
   return result;
}
}  // namespace

TEST_CASE(machinePartsAreClosedQuadMeshes)
{
   for (const auto& example : examples())
   {
      for (const int segments : {8, 48, 96})
      {
         const auto mesh = machinePartMesh(machinePart(example), segments);
         CHECK(mesh.has_value());
         if (!mesh)
         {
            continue;
         }
         const bool quads = std::ranges::all_of(mesh->faces, [](const PolygonFace& face) { return face.quad(); });
         const auto folded = std::ranges::count_if(mesh->faces, [&](const PolygonFace& face) { return isFolded(*mesh, face); });
         const bool closed = isClosed(*mesh);
         const bool good = quads && closed && (folded == 0) && (mesh->triangulate().volume() > 0);
         if (!good)
         {
            std::printf(
               "  %s (%g, %g), %d segments: closed %d, %d folded\n",
               example.type.c_str(),
               example.values[0],
               example.values.back(),
               segments,
               closed,
               static_cast<int>(folded)
            );
         }
         CHECK(good);
      }
   }
}

TEST_CASE(aGearWithoutRoomForItsBoreHasNoPlannedMesh)
{
   CHECK(!machinePartMesh(machinePart({"spur_gear", {20, 1, 6, 17.4f}}), 48));
}
