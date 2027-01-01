#include <algorithm>
#include <array>
#include <glm/glm.hpp>
#include <string>
#include <utility>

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
               if (node.parameters[i].label.ends_with("(0: std)") && (!only_first || (own_sizes == 0)))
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
