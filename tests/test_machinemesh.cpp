#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/machinemesh.h"
#include "core/nodelibrary.h"
#include "cpusdf/cpuscene.h"
#include "meshchecks.h"

namespace
{
struct Example
{
   std::string type;
   std::vector<float> values;
};

const NodeLibrary& loadedLibrary()
{
   static const NodeLibrary library = []
   {
      NodeLibrary loaded;
      loaded.loadEmbedded();
      return loaded;
   }();
   return library;
}

/// \brief a part with these values; the ones an example leaves out keep their defaults.
SceneObject machinePart(const Example& example)
{
   SceneObject part;
   part.shape.type_id = example.type;
   for (const auto& parameter : loadedLibrary().find(example.type)->parameters)
   {
      part.shape.values.push_back(parameter.default_value);
   }
   for (size_t i = 0; i < example.values.size(); ++i)
   {
      part.shape.values.at(i).x = example.values[i];
   }
   return part;
}

/// \brief returns true if the point lies in one of the mesh's bodies, from the surfaces above it.
bool isInside(const PolygonMesh& mesh, const glm::vec3& point)
{
   int winding = 0;
   const auto countAbove = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
   {
      const bool beside = (std::max({a.x, b.x, c.x}) < point.x) || (std::min({a.x, b.x, c.x}) > point.x) ||
                          (std::max({a.y, b.y, c.y}) < point.y) || (std::min({a.y, b.y, c.y}) > point.y);
      if (beside)
      {
         return;
      }
      const auto side = [&](const glm::vec3& from, const glm::vec3& to)
      { return (to.x - from.x) * (point.y - from.y) - (to.y - from.y) * (point.x - from.x); };
      const float u = side(b, c);
      const float v = side(c, a);
      const float w = side(a, b);
      const bool up = (u > 0.f) && (v > 0.f) && (w > 0.f);
      const bool down = (u < 0.f) && (v < 0.f) && (w < 0.f);
      if ((up || down) && ((u * a.z + v * b.z + w * c.z) / (u + v + w) > point.z))
      {
         winding += up ? 1 : -1;
      }
   };
   for (const auto& face : mesh.faces)
   {
      const auto corner = [&](size_t i) -> const glm::vec3& { return mesh.positions[face.corners[i]]; };
      countAbove(corner(0), corner(1), corner(2));
      countAbove(corner(0), corner(2), corner(3));
   }
   return winding != 0;
}

/// \brief what is wrong with the mesh of a part, or nothing: it has to be whole and to fill the same space as its shader.
std::string meshProblem(SceneObject part)
{
   const auto mesh = machinePartMesh(part, 96);
   Scene scene;
   const int id = scene.insert(std::move(part), scene.root().id, 0);
   const CpuObjectSdf shape(scene, loadedLibrary(), id);
   if (!mesh || !shape.valid())
   {
      return "no mesh or no distance";
   }
   if (!isClosed(*mesh))
   {
      return "open";
   }
   if (std::ranges::any_of(mesh->faces, [&](const PolygonFace& face) { return isFolded(*mesh, face); }))
   {
      return "folded";
   }
   glm::vec3 low(mesh->positions.front());
   glm::vec3 high(low);
   for (const auto& position : mesh->positions)
   {
      low = glm::min(low, position);
      high = glm::max(high, position);
   }
   const auto extent = high - low;
   const float allowed = 0.003f * std::max({extent.x, extent.y, extent.z});
   const auto place = [](const glm::vec3& point)
   { return " at " + std::to_string(point.x) + " " + std::to_string(point.y) + " " + std::to_string(point.z); };
   for (const auto& position : mesh->positions)
   {
      if (const float outside = shape.distance(position); outside > allowed)
      {
         return "vertex " + std::to_string(outside) + " mm outside" + place(position);
      }
   }
   // points all over the box and close to the surface
   std::mt19937 random(1);
   std::uniform_real_distribution<float> share(0.f, 1.f);
   const auto anywhere = [&] { return glm::vec3(share(random), share(random), share(random)); };
   constexpr int points = 400;
   for (int i = 0; i < points; ++i)
   {
      const auto& vertex = mesh->positions[random() % mesh->positions.size()];
      const auto point =
         (i % 2 == 0) ? low - 0.1f * extent + 1.2f * extent * anywhere() : vertex + 10.f * allowed * (2.f * anywhere() - 1.f);
      const float distance = shape.distance(point);
      if ((std::abs(distance) > allowed) && (isInside(*mesh, point) != (distance < 0.f)))
      {
         return ((distance < 0.f) ? "mesh lacks a place " : "mesh fills a place ") + std::to_string(distance) + " mm deep" + place(point);
      }
   }
   return {};
}

std::vector<Example> examples()
{
   std::vector<Example> result{
      {"flange_bushing", {8, 12, 12, 18, 2}},
      {"flange_bushing", {8, 5, 3, 4, 5}},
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
      {"raised_panel", {60, 40, 2, 6, 0, 0.6f}},
      {"raised_panel", {60, 40, 2, 6, 1, 0.6f}},
      {"raised_panel", {60, 40, 2, 0, 0, 0}},
      {"raised_panel", {60, 40, 2, 0, 1, 1}},
      {"raised_panel", {80, 10, 5, 50, 0, 1}},
      {"raised_panel", {80, 10, 5, 50, 1, 50}},
      {"raised_panel", {10, 300, 0.5f, 4, 1, 0.4f}},
      {"raised_panel", {20, 20, 30, 9, 0, 100}},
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

TEST_CASE(aGearWithSpokesIsNotMeshedAsAWholeDisc)
{
   CHECK(!machinePartMesh(machinePart({"spur_gear", {20, 1, 6, 5, 0, 5, 0.16f, 0.26f, 0.11f, 0}}), 48));
}

TEST_CASE(partsWithSizesOfTheirOwnStayWholeAndMatchTheShader)
{
   struct Case
   {
      std::string name;
      SceneObject part;
   };
   std::vector<Case> cases;
   for (const auto& node : loadedLibrary().ofKind(NodeKind::Primitive))
   {
      const auto& parameters = node->parameters;
      const auto isOwnSize = [&](size_t i) { return parameters[i].zero_name == "standard"; };
      if (!isMachinePart(node->id) || std::ranges::none_of(parameters, [](const auto& spec) { return spec.zero_name == "standard"; }))
      {
         continue;
      }
      // the part as it comes, and with each other choice and each end of an angle
      std::vector<Example> variants{{node->id, {}}};
      for (size_t i = 0; i < parameters.size(); ++i)
      {
         const auto& spec = parameters[i];
         Example variant{node->id, {}};
         for (size_t before = 0; before < i; ++before)
         {
            variant.values.push_back(parameters[before].default_value.x);
         }
         const bool is_angle = spec.unit == ParameterUnit::Angle;
         for (const float value : {spec.min_value, spec.max_value, 1.f})
         {
            if (is_angle || ((spec.choices.size() > 1) && (value < static_cast<float>(spec.choices.size()))))
            {
               variants.push_back(variant);
               variants.back().values.push_back(value);
            }
         }
      }
      for (const auto& variant : variants)
      {
         const auto standard = machinePart(variant);
         const float radius = *machinePartRadius(standard);
         // much too small sizes, usual ones and very large ones, all at once and one at a time
         for (const float share : {0.f, 0.01f, 0.5f, 1.3f, 8.f})
         {
            for (size_t only = 0; only <= parameters.size(); ++only)
            {
               const bool all = only == parameters.size();
               if (!all && (!isOwnSize(only) || (share == 0.f)))
               {
                  continue;
               }
               auto part = standard;
               for (size_t i = 0; i < parameters.size(); ++i)
               {
                  if (isOwnSize(i) && (all || (i == only)))
                  {
                     part.shape.values[i].x = std::min(share * radius, parameters[i].max_value);
                  }
               }
               const auto place = std::to_string(&variant - variants.data());
               const auto what = all ? std::string("all") : parameters[only].name;
               cases.push_back({node->id + ", variant " + place + ", share " + std::to_string(share) + " of " + what, std::move(part)});
            }
         }
      }
   }
   CHECK(!cases.empty());

   // long threads make this slow, so several cases are compared at once
   std::vector<std::string> problems(cases.size());
   std::atomic<size_t> next = 0;
   {
      std::vector<std::thread> workers;
      const auto count = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
      for (unsigned worker = 0; worker < count; ++worker)
      {
         workers.emplace_back(
            [&]
            {
               for (size_t i = next++; i < cases.size(); i = next++)
               {
                  problems[i] = meshProblem(cases[i].part);
               }
            }
         );
      }
      std::ranges::for_each(workers, [](std::thread& worker) { worker.join(); });
   }
   for (size_t i = 0; i < cases.size(); ++i)
   {
      if (!problems[i].empty())
      {
         std::printf("  %s: %s\n", cases[i].name.c_str(), problems[i].c_str());
      }
      CHECK(problems[i].empty());
   }
}
