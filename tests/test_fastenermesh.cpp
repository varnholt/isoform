#include <algorithm>
#include <array>
#include <functional>
#include <glm/glm.hpp>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/fastenermesh.h"
#include "core/metricsizes.h"
#include "core/nodelibrary.h"
#include "cpusdf/cpuscene.h"
#include "meshchecks.h"

namespace
{
SceneObject fastener(const std::string& type, float size, bool threaded, float clearance = 0.f)
{
   SceneObject part;
   part.shape.type_id = type;
   part.shape.values = {glm::vec4(size)};
   const glm::vec4 real_thread(threaded ? 1.f : 0.f);
   if (type.ends_with("_nut") || (type == "heat_insert"))
   {
      part.shape.values.insert(part.shape.values.end(), {real_thread, glm::vec4(clearance)});
   }
   else if (type.ends_with("_rivet"))
   {
      part.shape.values.emplace_back(5.f * metricSize(size).diameter);
   }
   else if (type.starts_with("standoff"))
   {
      const float length = 4.f * metricSize(size).diameter;
      part.shape.type_id = "standoff";
      part.shape.values.insert(
         part.shape.values.end(), {glm::vec4(length), glm::vec4((type == "standoff") ? length : 0.f), real_thread, glm::vec4(clearance)}
      );
   }
   else if (!type.ends_with("washer"))
   {
      const float length = 5.f * metricSize(size).diameter;
      part.shape.values.insert(part.shape.values.end(), {glm::vec4(length), real_thread, glm::vec4(0.5f * length), glm::vec4(clearance)});
   }
   return part;
}
}  // namespace

TEST_CASE(fastenersAreClosedQuadMeshesInEverySize)
{
   for (const std::string type :
        {"socket_screw",
         "hex_bolt",
         "countersunk_screw",
         "button_screw",
         "metric_nut",
         "lock_nut",
         "cap_nut",
         "washer",
         "pan_screw",
         "thumb_screw",
         "heat_insert",
         "standoff",
         "standoff without a stud",
         "dome_rivet"})
   {
      for (size_t size = 0; size < metric_sizes.size(); ++size)
      {
         for (const bool threaded : {true, false})
         {
            for (const int segments : {8, 48, 96})
            {
               const float clearance = (segments == 48) ? 0.5f : 0.f;
               const auto mesh = fastenerMesh(fastener(type, static_cast<float>(size), threaded, clearance), segments);
               CHECK(mesh.has_value());
               if (!mesh)
               {
                  continue;
               }
               const bool quads = std::ranges::all_of(mesh->faces, [](const PolygonFace& face) { return face.quad(); });
               const auto folded = std::ranges::count_if(mesh->faces, [&](const PolygonFace& face) { return isFolded(*mesh, face); });
               const bool good = quads && isClosed(*mesh) && (folded == 0) && (mesh->triangulate().volume() > 0);
               if (!good)
               {
                  std::printf(
                     "  %s %s, threaded %d, %d segments: %d folded\n",
                     type.c_str(),
                     metric_sizes[size].name,
                     threaded,
                     segments,
                     static_cast<int>(folded)
                  );
               }
               CHECK(good);
            }
         }
      }
   }
}

TEST_CASE(modifiedFastenersAreNotReplacedByThePlannedMesh)
{
   auto part = fastener("washer", 5.f, true);
   part.modifiers.emplace_back();
   CHECK(!fastenerMesh(part, 48));
}

TEST_CASE(screwsWithSizesOfTheirOwnFitHolesWithTheSameSizes)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto make = [&](const std::string& type, const std::vector<std::pair<std::string, float>>& values)
   {
      const NodeType& node = *library.find(type);
      auto part = Scene().makeShape(node, *library.find("union"));
      for (const auto& [name, value] : values)
      {
         part.shape.values.at(static_cast<size_t>(node.parameterIndex(name))).x = value;
      }
      return localObjectDistance(part, library);
   };
   struct Pair
   {
      std::function<float(glm::vec3)> screw;
      std::function<float(glm::vec3)> hole;
      float seat;  //!< height of the screw's seat in the hole
   };
   constexpr float standard_pocket = 6.4f;  // for M6, the default size
   for (const float wide : {0.f, 20.f})
   {
      const float high = (wide > 0.f) ? 9.f : 0.f;
      const std::array<Pair, 2> pairs{
         {{make("socket_screw", {{"threaded", 0.f}, {"head_width", wide}, {"head_height", high}}),
           make("counterbore_hole", {{"depth", 40.f}, {"head_width", wide}, {"head_height", high}}),
           (wide > 0.f) ? -high : -standard_pocket},
          {make("countersunk_screw", {{"threaded", 0.f}, {"head_width", wide}}),
           make("countersunk_hole", {{"depth", 40.f}, {"head_width", wide}}),
           0.f}}
      };
      for (const auto& pair : pairs)
      {
         float sticks_out = 0.f;
         for (float z = -25.f; z < 12.f; z += 0.25f)
         {
            for (float x = 0.f; x < 15.f; x += 0.1f)
            {
               const glm::vec3 point(x, 0.f, z);
               if (pair.screw(point) < 0.f)
               {
                  sticks_out = std::max(sticks_out, pair.hole(point + glm::vec3(0.f, 0.f, pair.seat)));
               }
            }
         }
         CHECK(sticks_out < 0.02f);
         CHECK(pair.hole({0.49f * wide, 0.f, -0.05f}) < 0.f);
      }
   }
}

TEST_CASE(countersunkScrewsOfEverySizeSitFlushInTheirHole)
{
   NodeLibrary library;
   library.loadEmbedded();
   for (std::size_t size = 0; size < metric_sizes.size(); ++size)
   {
      const auto make = [&](const std::string& type, const std::string& option, float value)
      {
         const NodeType& node = *library.find(type);
         auto part = Scene().makeShape(node, *library.find("union"));
         part.shape.values.at(static_cast<std::size_t>(node.parameterIndex("size"))).x = static_cast<float>(size);
         part.shape.values.at(static_cast<std::size_t>(node.parameterIndex(option))).x = value;
         return localObjectDistance(part, library);
      };
      const auto screw = make("countersunk_screw", "threaded", 0.f);
      const auto hole = make("countersunk_hole", "depth", 40.f);
      float least_gap = 1.f;
      for (float z = -19.f; z < 0.f; z += 0.05f)
      {
         for (float r = 0.f; r < 13.f; r += 0.05f)
         {
            if (screw({r, 0.f, z}) < 0.f)
            {
               least_gap = std::min(least_gap, -hole({r, 0.f, z}));
            }
         }
      }
      CHECK(least_gap > 0.05f);
      // no wider at the surface than the head and its gap
      CHECK(hole({metric_sizes[size].diameter + 0.15f, 0.f, -0.01f}) > 0.f);
   }
}

TEST_CASE(fastenersWithSizesOfTheirOwnStayWholeAndMatchTheShader)
{
   NodeLibrary library;
   library.loadEmbedded();
   for (const std::string type :
        {"washer",
         "metric_nut",
         "lock_nut",
         "cap_nut",
         "heat_insert",
         "dome_rivet",
         "standoff",
         "socket_screw",
         "hex_bolt",
         "button_screw",
         "pan_screw",
         "thumb_screw",
         "countersunk_screw"})
   {
      const NodeType& node = *library.find(type);
      for (const float size : {0.f, 5.f, 8.f})
      {
         // the standard sizes, much too small ones, usual ones of someone's own, and very large ones
         for (const auto& [share, only_first] : std::array<std::pair<float, bool>, 7>{
                 {{0.f, false}, {0.01f, false}, {1.3f, false}, {6.f, false}, {0.01f, true}, {1.3f, true}, {6.f, true}}
              })
         {
            Scene scene;
            auto part = scene.makeShape(node, *library.find("union"));
            part.shape.values[0].x = size;
            int own_sizes = 0;
            for (size_t i = 1; i < node.parameters.size(); ++i)
            {
               if ((node.parameters[i].zero_name == "standard") && (!only_first || (own_sizes == 0)))
               {
                  ++own_sizes;
                  part.shape.values[i].x = share * (1.5f + 0.25f * static_cast<float>(i)) * metricSize(size).diameter;
               }
            }
            CHECK(own_sizes > 0);
            const auto mesh = fastenerMesh(part, 96);
            const int id = scene.insert(std::move(part), scene.root().id, 0);
            const CpuObjectSdf shape(scene, library, id);
            CHECK(mesh.has_value() && shape.valid());
            if (!mesh || !shape.valid())
            {
               continue;
            }
            const auto folded = std::ranges::count_if(mesh->faces, [&](const PolygonFace& face) { return isFolded(*mesh, face); });
            float off = 0.f;
            glm::vec3 worst{0.f};
            for (const auto& position : mesh->positions)
            {
               const float here = std::abs(shape.distance(position));
               worst = (here > off) ? position : worst;
               off = std::max(off, here);
            }
            const bool good = isClosed(*mesh) && (folded == 0) && (off < 0.03f * metricSize(size).diameter);
            if (!good)
            {
               std::printf(
                  "  %s %s, share %.2f%s: closed %d, %d folded, %.3f mm off at %.2f %.2f %.2f\n",
                  type.c_str(),
                  metricSize(size).name,
                  share,
                  only_first ? ", only the first" : "",
                  isClosed(*mesh),
                  static_cast<int>(folded),
                  off,
                  worst.x,
                  worst.y,
                  worst.z
               );
            }
            CHECK(good);
         }
      }
   }
}
