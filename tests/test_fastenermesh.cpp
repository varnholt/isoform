#include <algorithm>
#include <glm/glm.hpp>
#include <map>
#include <string>
#include <utility>

#include "check.h"
#include "core/fastenermesh.h"
#include "core/metricsizes.h"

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
   else if ((type == "set_screw") || (type == "threaded_rod"))
   {
      const float length = 5.f * metricSize(size).diameter;
      part.shape.values.insert(part.shape.values.end(), {glm::vec4(length), real_thread, glm::vec4(clearance)});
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

/// \brief returns true if every edge joins two faces that run along it in opposite directions.
bool isClosed(const PolygonMesh& mesh)
{
   std::map<std::pair<uint32_t, uint32_t>, int> edges;
   for (const auto& face : mesh.faces)
   {
      for (size_t i = 0; i < 4; ++i)
      {
         ++edges[{face.corners[i], face.corners[(i + 1) % 4]}];
      }
   }
   return std::ranges::all_of(
      edges,
      [&](const auto& edge)
      {
         const auto other = edges.find({edge.first.second, edge.first.first});
         return (edge.second == 1) && (other != edges.end()) && (other->second == 1);
      }
   );
}

bool isFolded(const PolygonMesh& mesh, const PolygonFace& face)
{
   const auto corner = [&](size_t i) { return glm::dvec3(mesh.positions[face.corners[i % 4]]); };
   const auto normal = [&](size_t i) { return glm::cross(corner(i + 1) - corner(i), corner(i + 2) - corner(i + 1)); };
   return (glm::dot(normal(0), normal(1)) <= 0) || (glm::dot(normal(0), normal(2)) <= 0) || (glm::dot(normal(0), normal(3)) <= 0);
}
}  // namespace

TEST_CASE(fastenersAreClosedQuadMeshesInEverySize)
{
   for (const std::string type :
        {"socket_screw",
         "hex_bolt",
         "countersunk_screw",
         "button_screw",
         "set_screw",
         "threaded_rod",
         "metric_nut",
         "lock_nut",
         "flange_nut",
         "cap_nut",
         "washer",
         "pan_screw",
         "thumb_screw",
         "square_nut",
         "wing_nut",
         "spring_washer",
         "heat_insert",
         "standoff",
         "standoff without a stud",
         "dome_rivet",
         "flat_rivet"})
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
