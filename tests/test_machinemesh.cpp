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
      {"spur_gear", {20, 1, 6, 5, 0}},
      {"spur_gear", {8, 2, 4, 3, 0.2f}},
      {"spur_gear", {90, 0.5f, 3, 12, 0}},
      {"knurled_knob", {20, 16, 36, 6}},
      {"knurled_knob", {40, 10, 13, 0}},
      {"pointer_knob", {24, 15, 6}},
      {"pointer_knob", {60, 12, 0}},
      {"pointer_knob", {10, 30, 6}},
      {"mounting_plate", {60, 40, 3, 5, 2, 2, 8, 4, 0}},
      {"mounting_plate", {60, 40, 3, 5, 2, 2, 8, 4, 1}},
      {"mounting_plate", {200, 30, 5, 0, 6, 1, 15, 6, 1}},
      {"mounting_plate", {20, 20, 0.5f, 100, 1, 1, 10, 8, 1}},
      {"mounting_plate", {100, 100, 2, 2, 12, 12, 1, 0, 0}},
      {"l_bracket", {30, 30, 20, 2, 1, 4}},
      {"l_bracket", {60, 15, 80, 3, 3, 3}},
      {"l_bracket", {5, 40, 3, 30, 1, 8}},
      {"u_bracket", {50, 30, 25, 2, 2, 1, 4}},
      {"u_bracket", {20, 60, 100, 5, 1, 4, 6}},
      {"u_bracket", {8, 5, 3, 1, 3, 1, 2}},
      {"pipe_clamp", {20, 16, 2, 4}},
      {"pipe_clamp", {100, 40, 3, 7}},
      {"pipe_clamp", {3, 3, 20, 0}},
      {"hinge", {50, 24, 2, 120, 1, 3, 3, 0.15f, 0}},
      {"hinge", {100, 40, 3, 0, 2, 4, 5, 0.3f, 0}},
      {"hinge", {20, 10, 1, 180, 0, 1, 1, 0.1f, 1}},
      {"hinge", {30, 20, 1.5f, 45, 0, 2, 2, 1, 2}},
      {"pull_handle", {96, 35, 10, 18, 4}},
      {"pull_handle", {200, 60, 20, 0, 8}},
      {"pull_handle", {10, 5, 60, 5, 0}},
      {"slot_profile", {0, 60}},
      {"slot_profile", {1, 500}},
      {"slot_profile", {2, 5}},
      {"i_beam", {100, 55, 4.1f, 5.7f, 7, 200}},
      {"i_beam", {50, 100, 60, 40, 0, 30}},
      {"i_beam", {300, 20, 1, 1, 50, 20}},
      {"box_section", {40, 40, 3, 6, 100}},
      {"box_section", {100, 20, 1, 0, 10}},
      {"box_section", {20, 30, 50, 50, 300}},
      {"gusset_plate", {50, 50, 4, 8, 6, 14}},
      {"gusset_plate", {100, 30, 4, 0, 0, 2}},
      {"gusset_plate", {30, 80, 2, 50, 50, 100}},
      {"pipe_elbow", {22, 2, 30, 90, 10}},
      {"pipe_elbow", {22, 20, 1, 180, 0}},
      {"pipe_elbow", {100, 5, 100, 10, 40}},
      {"pipe_tee", {22, 2, 70, 35, 10, 0}},
      {"pipe_tee", {22, 2, 70, 35, 10, 1}},
      {"pipe_tee", {30, 20, 2, 1, 0, 0}},
      {"pipe_tee", {10, 1, 200, 100, 0, 1}},
      {"pipe_flange", {22, 2, 64, 6, 16, 6, 5}},
      {"pipe_flange", {100, 10, 20, 5, 0, 24, 8}},
      {"pipe_flange", {10, 1, 100, 20, 60, 3, 2}},
      {"hand_wheel", {80, 9, 5, 22, 8}},
      {"hand_wheel", {80, 100, 8, 1, 100}},
      {"hand_wheel", {300, 10, 3, 200, 10}},
      {"vent_plate", {80, 60, 2.5f, 6, 3.5f, 11, 5, 2}},
      {"vent_plate", {20, 100, 2, 1, 50, 1, 50, 8}},
      {"vent_plate", {200, 30, 2, 20, 1, 100, 0, 0}},
      {"access_hatch", {100, 75, 6, 9, 14, 1}},
      {"access_hatch", {300, 40, 20, 100, 0, 1}},
      {"access_hatch", {30, 60, 2, 1, 100, 0}},
      {"rocker_switch", {13, 19, 12, 0}},
      {"rocker_switch", {60, 20, -15, 1}},
      {"rocker_switch", {10, 80, 0, 2}},
      {"round_connector", {16, 4, 0, 2, 0}},
      {"round_connector", {40, 12, 1, 3, 0}},
      {"round_connector", {4, 1, 1, 8, 1}},
      {"round_connector", {120, 6, 0, 0, 2}},
      {"usb_c_port", {7.35f, 1, 0}},
      {"usb_c_port", {5, 0, 1}},
      {"usb_c_port", {20, 1, 2}},
      {"heat_sink", {40, 40, 20, 4, 9, 1.4f, 0}},
      {"heat_sink", {40, 40, 20, 4, 9, 1.4f, 7}},
      {"heat_sink", {10, 200, 2, 50, 2, 30, 0}},
      {"heat_sink", {4, 4, 30, 1, 60, 1, 40}},
      {"boards", {80, 100, 6, 5, 0.8f, 0.8f, 1.5f, 1}},
      {"boards", {300, 10, 2, 1, 5, 5, 0, 0}},
      {"boards", {20, 200, 30, 20, 1, 0.1f, 50, 999}},
      {"staves", {30, 36, 90, 4, 18, 0.3f, 0.7f, 360}},
      {"staves", {30, 30, 80, 4, 9, 0.3f, 0.7f, 180}},
      {"staves", {40, 25, 20, 100, 2, 5, 10, 360}},
      {"staves", {10, 14, 30, 1, 60, 0.02f, 0.1f, 60}},
      {"hoop", {30, 36, 90, 0.2f, 6, 0.8f, 2, 0, 360}},
      {"hoop", {30, 36, 90, 0, 6, 0.8f, 12, 1, 360}},
      {"hoop", {30, 30, 80, 0.5f, 10, 1, 5, 1, 180}},
      {"hoop", {30, 45, 60, 1, 100, 3, 0, 0, 90}},
      {"strap", {80, 10, 1.2f, 5, 5, 3}},
      {"strap", {80, 10, 1.2f, 0, 0, 3}},
      {"strap", {10, 60, 20, 3, 1, 50}},
      {"strap", {500, 10, 1, 2, 40, 4}},
      {"corner_guard", {18, 1.2f, 2, 1}},
      {"corner_guard", {18, 1.2f, 0.3f, 1}},
      {"corner_guard", {10, 30, 30, 0}},
      {"chain", {11, 14, 9, 2.4f, 100}},
      {"chain", {4, 14, 9, 2.4f, 0}},
      {"chain", {1, 20, 20, 10, 330}},
      {"chain", {30, 40, 10, 1, 330}},
      {"rope", {100, 8, 3, 26, 1, 60}},
      {"rope", {60, 8, 4, 40, 0, 0}},
      {"rope", {30, 10, 6, 5, 1, 330}}
   };
   for (int i = 0; i < 6; ++i)
   {
      result.push_back({"indicator_lamp", {static_cast<float>(i), static_cast<float>(i % 3), static_cast<float>(i / 3), 2}});
      result.push_back({"indicator_lamp", {static_cast<float>(i), static_cast<float>(i % 3), 2, 2}});
      result.push_back({"cooling_fan", {static_cast<float>(i), 5.f + 10.f * static_cast<float>(i), 3.f + 2.f * static_cast<float>(i), 0}});
      result.push_back({"cooling_fan", {static_cast<float>(i), 25, 7, 1.f + static_cast<float>(i % 2)}});
   }
   for (int i = 0; i < 5; ++i)
   {
      const float threaded = (i % 2 == 0) ? 1.f : 0.f;
      result.push_back({"cable_gland", {static_cast<float>(i), 25, threaded, 0, 2, 1}});
      result.push_back({"cable_gland", {static_cast<float>(i), 1, 1.f - threaded, 0.2f, 0, 0}});
   }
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
   CHECK(!machinePartMesh(machinePart({"spur_gear", {20, 1, 6, 17.4f, 0}}), 48));
}
