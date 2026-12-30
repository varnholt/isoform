#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "check.h"
#include "core/seamproto.h"

namespace
{
constexpr auto degrees_per_radian = 180.0 / 3.14159265358979323846;

/// \brief what the owner asked to be measured, for one laid-out case.
struct Metrics
{
   int faces = 0;
   int quads = 0;
   int folded = 0;           //!< quads whose corners do not turn the same way as the face normal
   int openEdges = 0;        //!< edges used by one face only
   int badEdges = 0;         //!< edges used twice in the same direction, or by three faces or more
   double angleDevMean = 0;  //!< mean |corner angle - 90 degrees|
   double angleDevMax = 0;   //!< worst |corner angle - 90 degrees|
   double edgeRatio = 0;     //!< longest edge over shortest edge
};

Metrics measure(const seamproto::Layout& layout)
{
   Metrics m;
   const auto& mesh = layout.mesh;
   std::map<std::pair<uint32_t, uint32_t>, int> directed;
   std::map<std::pair<uint32_t, uint32_t>, int> undirected;
   double shortest = 1e30;
   double longest = 0.0;
   double angleSum = 0.0;
   int angleCount = 0;

   for (const auto& face : mesh.faces)
   {
      ++m.faces;
      const int n = face.cornerCount();
      if (n == 4)
      {
         ++m.quads;
      }

      for (int i = 0; i < n; ++i)
      {
         const uint32_t from = face.corners[i];
         const uint32_t to = face.corners[(i + 1) % n];
         ++directed[{from, to}];
         ++undirected[{std::min(from, to), std::max(from, to)}];
         const double len = glm::distance(mesh.positions[from], mesh.positions[to]);
         shortest = std::min(shortest, len);
         longest = std::max(longest, len);
      }

      if (n != 4)
      {
         continue;
      }

      const auto& p0 = mesh.positions[face.corners[0]];
      const auto& p1 = mesh.positions[face.corners[1]];
      const auto& p2 = mesh.positions[face.corners[2]];
      const auto& p3 = mesh.positions[face.corners[3]];
      const glm::vec3 normal = glm::cross(p2 - p0, p3 - p1);
      const glm::vec3 corners[4] = {p0, p1, p2, p3};
      bool folded = false;
      for (int i = 0; i < 4; ++i)
      {
         const glm::vec3 prev = corners[(i + 3) % 4] - corners[i];
         const glm::vec3 next = corners[(i + 1) % 4] - corners[i];
         if (glm::dot(glm::cross(next, prev), normal) <= 0.0f)
         {
            folded = true;
         }
         const double cosine = glm::dot(glm::normalize(prev), glm::normalize(next));
         const double angle = std::acos(std::clamp(cosine, -1.0, 1.0)) * degrees_per_radian;
         const double dev = std::abs(angle - 90.0);
         angleSum += dev;
         ++angleCount;
         m.angleDevMax = std::max(m.angleDevMax, dev);
      }
      if (folded)
      {
         ++m.folded;
      }
   }

   for (const auto& [edge, count] : undirected)
   {
      if (count == 1)
      {
         ++m.openEdges;
      }
      else if (count > 2)
      {
         ++m.badEdges;
      }
      else
      {
         const auto [a, b] = edge;
         if (directed[{a, b}] != 1 || directed[{b, a}] != 1)
         {
            ++m.badEdges;
         }
      }
   }

   m.angleDevMean = angleCount > 0 ? angleSum / angleCount : 0.0;
   m.edgeRatio = shortest > 0.0 ? longest / shortest : 0.0;
   return m;
}

void printMetrics(const char* name, const Metrics& m)
{
   std::printf(
      "  %s: faces %d, quads %d, folded %d, open edges %d, bad edges %d, angle dev mean %.1f max %.1f, edge ratio %.2f\n",
      name,
      m.faces,
      m.quads,
      m.folded,
      m.openEdges,
      m.badEdges,
      m.angleDevMean,
      m.angleDevMax,
      m.edgeRatio
   );
}

/// \brief parts that use each vertex: the seam vertices are those used by more than one part.
std::map<uint32_t, std::set<int>> partsByVertex(const seamproto::Layout& layout)
{
   std::map<uint32_t, std::set<int>> parts;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& face = layout.mesh.faces[f];
      for (int i = 0; i < face.cornerCount(); ++i)
      {
         parts[face.corners[i]].insert(layout.facePart[f]);
      }
   }
   return parts;
}

/// \brief the number of edges between each pair of parts, by their numbers in ascending order.
std::map<std::pair<int, int>, int> seamEdges(const seamproto::Layout& layout)
{
   std::map<std::pair<uint32_t, uint32_t>, std::set<int>> partsByEdge;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& face = layout.mesh.faces[f];
      for (int i = 0; i < face.cornerCount(); ++i)
      {
         const auto [from, to] = std::minmax(face.corners[i], face.corners[(i + 1) % face.cornerCount()]);
         partsByEdge[{from, to}].insert(layout.facePart[f]);
      }
   }
   std::map<std::pair<int, int>, int> counts;
   for (const auto& [edge, parts] : partsByEdge)
   {
      if (parts.size() == 2)
      {
         ++counts[{*parts.begin(), *parts.rbegin()}];
      }
   }
   return counts;
}

Metrics checkClosedAllQuads(const char* name, const seamproto::Layout& layout)
{
   const auto m = measure(layout);
   printMetrics(name, m);
   CHECK(m.faces > 0);
   CHECK(m.quads == m.faces);
   CHECK(m.folded == 0);
   CHECK(m.openEdges == 0);
   CHECK(m.badEdges == 0);
   return m;
}
}  // namespace

// The plate and the tube meet on two circles, one above and one below the plate. Both circles must carry the
// same number of edges, as the tube itself has, or the seam is not shared.
TEST_CASE(seam_plate_with_cylinder_is_closed_all_quads)
{
   const auto layout = seamproto::plateWithCylinder(1.0f, 0.5f, 0.4f, 0.2f);
   const auto m = measure(layout);
   printMetrics("plate with cylinder", m);
   CHECK(m.faces > 0);
   CHECK(m.quads == m.faces);
   CHECK(m.folded == 0);
   CHECK(m.openEdges == 0);
   CHECK(m.badEdges == 0);
}

TEST_CASE(seam_plate_with_cylinder_shares_one_count_per_circle)
{
   const float radius = 0.4f;
   const float thickness = 0.5f;
   const auto layout = seamproto::plateWithCylinder(1.0f, thickness, radius, 0.2f);
   const auto parts = partsByVertex(layout);

   int topSeam = 0;
   int bottomSeam = 0;
   for (const auto& [vertex, used] : parts)
   {
      if (used.size() < 2)
      {
         continue;
      }
      const auto& p = layout.mesh.positions[vertex];
      if (p.z > 0.0f)
      {
         ++topSeam;
      }
      else
      {
         ++bottomSeam;
      }
   }
   std::printf("  seam vertices: top %d, bottom %d, seam counts %zu\n", topSeam, bottomSeam, layout.seamCounts.size());
   CHECK(topSeam > 0);
   CHECK(topSeam == bottomSeam);
   CHECK(layout.seamCounts.size() == 2);
   CHECK(layout.seamCounts.size() == 2 && layout.seamCounts[0] == layout.seamCounts[1]);
   CHECK(layout.seamCounts.size() == 2 && layout.seamCounts[0] == topSeam);
}

TEST_CASE(seam_plate_with_cylinder_flow_is_smooth_enough)
{
   const auto layout = seamproto::plateWithCylinder(1.0f, 0.5f, 0.4f, 0.2f);
   const auto m = measure(layout);
   printMetrics("plate with cylinder flow", m);
   CHECK(m.angleDevMax < 40.0);
   CHECK(m.edgeRatio < 2.5);
}

// A small hole must not stretch the plate: its quads keep their size however few edges the hole has. A wide hole leaves a
// thin frame, where some stretch stays. No size may cut off the plate's corners.
TEST_CASE(seam_plate_with_cylinder_flow_does_not_depend_on_the_hole)
{
   struct Case
   {
      float radius;
      float targetEdge;
      double largestEdgeRatio;
   };
   for (const auto& c :
        {Case{0.1f, 0.1f, 2.5}, Case{0.15f, 0.2f, 2.5}, Case{0.3f, 0.05f, 2.5}, Case{0.7f, 0.1f, 3.0}, Case{0.9f, 0.2f, 5.0}})
   {
      const auto layout = seamproto::plateWithCylinder(1.0f, 0.5f, c.radius, c.targetEdge);
      const auto m = checkClosedAllQuads("plate with another hole", layout);
      CHECK(m.angleDevMax < 50.0);
      CHECK(m.edgeRatio < c.largestEdgeRatio);

      constexpr float tolerance = 1.0e-4f;
      const auto& positions = layout.mesh.positions;
      const auto corners = std::count_if(
         positions.begin(),
         positions.end(),
         [](const glm::vec3& p)
         { return std::abs(p.x) > 1.0f - tolerance && std::abs(p.y) > 1.0f - tolerance && std::abs(p.z) > 0.25f - tolerance; }
      );
      CHECK(corners == 8);
   }
}

TEST_CASE(seam_union_of_boxes_is_closed_all_quads)
{
   const auto layout = seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.5f);
   const auto m = measure(layout);
   printMetrics("union of two boxes", m);
   CHECK(m.faces > 0);
   CHECK(m.quads == m.faces);
   CHECK(m.folded == 0);
   CHECK(m.openEdges == 0);
   CHECK(m.badEdges == 0);
}

TEST_CASE(seam_union_of_boxes_flow_is_smooth)
{
   const auto layout = seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.5f);
   const auto m = measure(layout);
   printMetrics("union of two boxes flow", m);
   CHECK(m.angleDevMax < 1.0);
   CHECK(m.edgeRatio < 1.5);
   CHECK(layout.seamCounts.size() > 0);
}

// A cylinder that leaves a sphere beside its centre meets it on a curve in space. Both parts must stay on their own
// surface, share every seam vertex, and use the one count given for the seam.
TEST_CASE(seam_sphere_with_cylinder_shares_a_curved_seam)
{
   const float sphereRadius = 1.0f;
   const float cylinderRadius = 0.35f;
   const float offset = 0.5f;
   const float height = 1.6f;
   const auto layout = seamproto::sphereWithCylinder(sphereRadius, cylinderRadius, offset, height, 0.15f);
   checkClosedAllQuads("sphere with cylinder", layout);

   constexpr float tolerance = 1.0e-4f;
   int offSurface = 0;
   int seamVertices = 0;
   float seamLow = height;
   float seamHigh = -height;
   for (const auto& [vertex, parts] : partsByVertex(layout))
   {
      const auto& p = layout.mesh.positions[vertex];
      const bool onSphere = std::abs(glm::length(p) - sphereRadius) < tolerance;
      const float fromAxis = std::hypot(p.x - offset, p.y);
      const bool onTube = std::abs(fromAxis - cylinderRadius) < tolerance;
      const bool onCap = (std::abs(p.z - height) < tolerance) && (fromAxis < cylinderRadius + tolerance);
      if ((parts.contains(0) && !onSphere) || (parts.contains(1) && !onTube && !onCap))
      {
         ++offSurface;
      }
      if (parts.size() == 2)
      {
         ++seamVertices;
         seamLow = std::min(seamLow, p.z);
         seamHigh = std::max(seamHigh, p.z);
      }
   }
   std::printf("  seam vertices %d, seam height from %.2f to %.2f\n", seamVertices, seamLow, seamHigh);
   CHECK(offSurface == 0);
   CHECK(seamHigh - seamLow > cylinderRadius);
   CHECK(layout.seamCounts.size() == 1 && layout.seamCounts[0] == seamVertices);
}

// The same construction has to hold when the hole is small, centred, tilted far to the side, or takes most of the top.
TEST_CASE(seam_sphere_with_cylinder_flow_is_smooth_for_other_sizes)
{
   struct Case
   {
      const char* name;
      float cylinderRadius;
      float offset;
      float targetEdge;
   };
   for (const auto& c :
        {Case{"medium, beside the centre", 0.35f, 0.5f, 0.15f},
         Case{"thin, centred", 0.1f, 0.0f, 0.1f},
         Case{"thin, beside the centre", 0.12f, -0.7f, 0.1f},
         Case{"wide, centred", 0.8f, 0.0f, 0.15f}})
   {
      const auto layout = seamproto::sphereWithCylinder(1.0f, c.cylinderRadius, c.offset, 1.6f, c.targetEdge);
      const auto m = checkClosedAllQuads(c.name, layout);
      CHECK(m.angleDevMax < 60.0);
      CHECK(m.edgeRatio < 4.0);
   }
}

TEST_CASE(seam_sphere_with_cylinder_is_empty_without_one_closed_seam)
{
   CHECK(seamproto::sphereWithCylinder(1.0f, 0.5f, 0.6f, 1.6f, 0.15f).mesh.faces.empty());
   CHECK(seamproto::sphereWithCylinder(1.0f, 0.3f, 0.0f, 0.9f, 0.15f).mesh.faces.empty());
}

// Three overlapping balls: three seams run between the same two points, where all three parts meet. A part is closed all
// quads only with an even number of edges around it, so no seam can choose its count alone.
TEST_CASE(seam_three_spheres_meet_in_two_junctions)
{
   const std::array<seamproto::Sphere, 3> spheres{{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.1f, 0.0f, 0.1f}, 0.8f}, {{0.4f, 0.9f, 0.0f}, 0.7f}}};
   const auto layout = seamproto::unionOfThreeSpheres(spheres, 0.12f);
   checkClosedAllQuads("three spheres", layout);

   constexpr float tolerance = 1.0e-4f;
   int offSurface = 0;
   int junctions = 0;
   for (const auto& [vertex, parts] : partsByVertex(layout))
   {
      const auto& p = layout.mesh.positions[vertex];
      for (const int part : parts)
      {
         if (std::abs(glm::distance(p, spheres[part].centre) - spheres[part].radius) > tolerance)
         {
            ++offSurface;
         }
      }
      if (parts.size() == 3)
      {
         ++junctions;
      }
   }
   CHECK(offSurface == 0);
   CHECK(junctions == 2);

   const auto edges = seamEdges(layout);
   CHECK(layout.seamCounts.size() == 3);
   for (std::size_t s = 0; s < layout.seamCounts.size(); ++s)
   {
      const int part = static_cast<int>(s);
      const int next = (part + 1) % 3;
      const auto found = edges.find({std::min(part, next), std::max(part, next)});
      std::printf("  seam %d: count %d\n", part, layout.seamCounts[s]);
      CHECK(found != edges.end() && found->second == layout.seamCounts[s]);
      CHECK((layout.seamCounts[s] + layout.seamCounts[next]) % 2 == 0);
   }
}

TEST_CASE(seam_three_spheres_flow_is_smooth_for_other_sizes)
{
   struct Case
   {
      const char* name;
      std::array<seamproto::Sphere, 3> spheres;
      float targetEdge;
      double largestEdgeRatio;
   };
   // The slice ends in two sharp tips, where the seams close in on each other and the edges have to get short.
   for (const auto& c :
        {Case{"unequal", {{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.1f, 0.0f, 0.1f}, 0.8f}, {{0.4f, 0.9f, 0.0f}, 0.7f}}}, 0.12f, 5.0},
         Case{"equal", {{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.2f, 0.0f, 0.0f}, 1.0f}, {{0.6f, 1.04f, 0.0f}, 1.0f}}}, 0.15f, 5.0},
         Case{"one large", {{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{0.95f, 0.2f, 0.0f}, 0.35f}, {{0.95f, -0.2f, 0.0f}, 0.35f}}}, 0.08f, 5.0},
         Case{"thin slice", {{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{0.5f, 0.0f, 0.0f}, 0.78f}, {{0.98f, 0.54f, 0.0f}, 0.84f}}}, 0.08f, 7.0}})
   {
      const auto m = checkClosedAllQuads(c.name, seamproto::unionOfThreeSpheres(c.spheres, c.targetEdge));
      CHECK(m.angleDevMax < 75.0);
      CHECK(m.edgeRatio < c.largestEdgeRatio);
   }
}

TEST_CASE(seam_three_spheres_are_empty_without_a_junction)
{
   CHECK(seamproto::unionOfThreeSpheres({{{{0, 0, 0}, 1.0f}, {{3, 0, 0}, 1.0f}, {{0, 3, 0}, 1.0f}}}, 0.2f).mesh.faces.empty());
   CHECK(seamproto::unionOfThreeSpheres({{{{0, 0, 0}, 1.0f}, {{1, 0, 0}, 1.0f}, {{2, 0, 0}, 1.0f}}}, 0.2f).mesh.faces.empty());
}
