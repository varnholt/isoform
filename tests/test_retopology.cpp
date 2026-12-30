#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <map>
#include <set>
#include "check.h"
#include "contourfield.h"
#include "core/fieldremesh.h"
#include "core/marchingtetrahedra.h"
#include "core/meshmetrics.h"
#include "core/quadremesh.h"
#include "core/regularize.h"
#include "core/remesh.h"
#include "core/retopology.h"

namespace
{
auto oriented(const Mesh& mesh)
{
   std::vector<std::array<uint32_t, 3>> faces;
   for (size_t t = 0; t < mesh.triangleCount(); ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      std::array<uint32_t, 3> f{v[0], v[1], v[2]};
      std::rotate(f.begin(), std::min_element(f.begin(), f.end()), f.end());
      faces.push_back(f);
   }
   std::sort(faces.begin(), faces.end());
   return faces;
}

float distanceToFixture(int shape, glm::vec3 p)
{
   const auto q = glm::abs(p) - glm::vec3(7.23f, 6.17f, 5.31f);
   const float box = glm::length(glm::max(q, 0.f)) + std::min(0.f, std::max({q.x, q.y, q.z}));
   const float bore = 2.37f - glm::length(glm::vec2(p));
   return shape == 0 ? glm::length(p) - 9.13f : shape == 1 ? box - 1.42f : std::max(box, bore);
}

DistanceGrid fixtureGrid(int shape, float step, float shift)
{
   DistanceGrid grid;
   grid.cell_size = step;
   grid.origin = glm::vec3(-12 + shift * step);
   grid.size = glm::ivec3(int(24 / step) + 1);
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            const auto p = grid.origin + step * glm::vec3(x, y, z);
            grid.values.push_back(distanceToFixture(shape, p));
         }
      }
   }
   return grid;
}

// A closed mesh can still hide a section of the rim inside a quad.
// Follow only visible edges near the known opening. Integrate the signed
// turn about its axis so that a small cycle on one side cannot pass.
bool wrapsBore(const PolygonMesh& mesh, float height, float tolerance)
{
   const auto& p = mesh.positions;
   std::vector<std::vector<uint32_t>> ring(p.size());
   auto nearRim = [&](glm::vec3 q) { return std::hypot(glm::length(glm::vec2(q)) - 2.37f, q.z - height) <= tolerance; };
   for (const auto& face : mesh.faces)
   {
      const auto& v = face.corners;
      const int count = face.quad() ? 4 : 3;
      for (int j = 0; j < count; ++j)
      {
         const auto a = v[j], b = v[(j + 1) % count];
         if (nearRim(p[a]) && nearRim(p[b]) && nearRim((p[a] + p[b]) * 0.5f))
         {
            ring[a].push_back(b);
            ring[b].push_back(a);
         }
      }
   }
   std::vector<bool> visited(p.size());
   std::vector<double> phase(p.size());
   for (uint32_t start = 0; start < p.size(); ++start)
   {
      if (visited[start] || ring[start].empty())
      {
         continue;
      }
      std::vector<uint32_t> todo{start};
      visited[start] = true;
      while (!todo.empty())
      {
         const auto a = todo.back();
         todo.pop_back();
         for (auto b : ring[a])
         {
            const glm::dvec2 u(p[a]), v(p[b]);
            const auto next = phase[a] + std::atan2(u.x * v.y - u.y * v.x, glm::dot(u, v));
            if (!visited[b])
            {
               phase[b] = next;
               visited[b] = true;
               todo.push_back(b);
            }
            else if (std::abs(next - phase[b]) > 6.)
            {
               return true;
            }
         }
      }
   }
   return false;
}

void report(const PolygonMesh& mesh, int shape, float step, float shift, const char* label = "baseline")
{
   std::set<std::pair<uint32_t, uint32_t>> edges;
   std::vector<int> degree(mesh.positions.size());
   std::vector<double> angles;
   double total = 0, covered = 0, sum = 0, squares = 0;
   size_t quads = 0;
   for (const auto& face : mesh.faces)
   {
      const auto& v = face.corners;
      const int count = face.quad() ? 4 : 3;
      quads += face.quad();
      for (int i = 0; i < count; ++i)
      {
         const auto j = (i + 1) % count;
         const glm::dvec3 p = mesh.positions[v[i]];
         const auto a = glm::dvec3(mesh.positions[v[j]]) - p;
         const auto b = glm::dvec3(mesh.positions[v[(i + count - 1) % count]]) - p;
         if (i == 1 || i == 3)
         {
            const double area = glm::length(glm::cross(a, b)) * 0.5;
            total += area;
            if (face.quad())
            {
               covered += area;
            }
         }
         if (face.quad())
         {
            angles.push_back(glm::degrees(std::asin(std::clamp(std::abs(glm::dot(glm::normalize(a), glm::normalize(b))), 0., 1.))));
         }
         if (edges.insert(std::minmax(v[i], v[j])).second)
         {
            ++degree[v[i]];
            ++degree[v[j]];
            sum += glm::length(a);
            squares += glm::dot(a, a);
         }
      }
   }
   CHECK(!angles.empty());
   if (angles.empty())
   {
      return;
   }
   std::sort(angles.begin(), angles.end());
   const auto euler = static_cast<int64_t>(degree.size()) - static_cast<int64_t>(edges.size()) + static_cast<int64_t>(mesh.faces.size());
   CHECK(euler == (shape == 2 ? 0 : 2));
   std::printf(
      "%s %d %.1f %.1f %zu %zu %.1f %.1f %.1f %.2f %.1f\n",
      label,
      shape,
      step,
      shift,
      mesh.faces.size() + quads,
      quads,
      100 * covered / total,
      angles[angles.size() * 95 / 100],
      angles.back(),
      std::sqrt(squares * edges.size() / (sum * sum) - 1),
      100. * std::count(degree.begin(), degree.end(), 4) / degree.size()
   );
}
}  // namespace

TEST_CASE(pairOnlyWellShapedNeighbours)
{
   Mesh m{{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {0, 1, 2, 0, 2, 3}};
   FlowConstraints flow;
   CHECK(pairTriangles(m, Pairing::FlowAligned, 40, &flow).has_value());
   CHECK(flow.size() == 4);
   for (size_t i = 0; i < flow.size(); ++i)
   {
      CHECK(flow[i].size() == 2);
      for (const auto& link : flow[i])
      {
         CHECK(link.neighbour != (i + 2) % 4);
         CHECK(std::abs(glm::length(link.across) - 1.f) < 1.e-5f);
         CHECK(std::abs(glm::dot(link.across, m.positions[i] - m.positions[link.neighbour])) < 1.e-5f);
      }
   }
   const auto square = pairTriangles(m);
   CHECK(square && square->faces.size() == 1 && square->faces.front().quad());
   CHECK(square && oriented(square->triangulate()) == oriented(m));
   for (auto point : {glm::vec3(0, 1, 2), glm::vec3(-2, 0.1, 0), glm::vec3(0, 0.001, 0)})
   {
      m.positions[3] = point;
      auto result = pairTriangles(m);
      CHECK(result && result->faces.size() == 2);
   }
   m.positions.push_back({0, 0, 1});
   for (const std::vector<uint32_t>& indices : std::vector<std::vector<uint32_t>>{
           {0, 1}, {0, 1, 5}, {0, 0, 2}, {0, 1, 2, 2, 1, 0}, {0, 1, 2, 2, 0, 3}, {0, 1, 2, 0, 2, 3, 2, 0, 4}
        })
   {
      m.indices = indices;
      CHECK(!pairTriangles(m));
   }
   m.positions[2] = {2, 0, 0};
   m.indices = {0, 1, 2};
   CHECK(!pairTriangles(m));
}

TEST_CASE(pairingPreservesClosedSurfaces)
{
   for (int shape = 0; shape < 3; ++shape)
   {
      for (float step : {1.f})
      {
         for (float shift : {0.f, 0.5f})
         {
            const auto input = polygonize(fixtureGrid(shape, step, shift));
            const auto result = pairTriangles(input);
            CHECK(result.has_value());
            if (!result)
            {
               continue;
            }
            const auto restored = result->triangulate();
            CHECK(restored.positions == input.positions);
            CHECK(oriented(restored) == oriented(input));
            CHECK(restored.isWatertight());
            const auto repeat = pairTriangles(input);
            CHECK(repeat && result->faces == repeat->faces);
            report(*result, shape, step, shift);
         }
      }
   }
}

TEST_CASE(remeshAtHalfBudget)
{
   for (int shape = 0; shape < 3; ++shape)
   {
      for (float step : {1.f})
      {
         for (float shift : {0.f, 0.5f})
         {
            const auto grid = fixtureGrid(shape, step, shift);
            const auto original = polygonize(grid);
            const size_t target = original.triangleCount() / 2;
            const auto result = remesh(grid, {target});
            CHECK(result.has_value());
            if (!result)
            {
               continue;
            }
            const auto& m = result->mesh;
            CHECK(m.isWatertight());
            CHECK(result->collapses * 2 + m.triangleCount() == original.triangleCount());
            CHECK(result->relaxed > 0);
            CHECK(result->reached_target);
            CHECK(std::abs(m.volume() / original.volume() - 1) < 0.05);
            const auto paired = pairTriangles(m);
            CHECK(paired.has_value());
            if (paired)
            {
               report(*paired, shape, step, shift, "adaptive");
            }
            double sum = 0;
            float worst = 0;
            size_t count = 0;
            const auto measure = [&](glm::vec3 p)
            {
               const auto d = std::abs(distanceToFixture(shape, p));
               sum += d * d;
               worst = std::max(worst, d);
               ++count;
            };
            for (auto p : m.positions)
            {
               measure(p);
            }
            for (size_t i = 0; i < m.indices.size(); i += 3)
            {
               auto a = m.positions[m.indices[i]], b = m.positions[m.indices[i + 1]], c = m.positions[m.indices[i + 2]];
               measure((a + b + c) / 3.f);
               measure((a + b) / 2.f);
               measure((a + c) / 2.f);
               measure((b + c) / 2.f);
            }
            std::printf("deviation %.5f %.5f\n", std::sqrt(sum / count), worst);
            CHECK(worst < step);
         }
      }
   }
}

TEST_CASE(remeshRejectsClippingAndReportsUnattainableBudget)
{
   auto grid = fixtureGrid(2, 1, 0);
   auto constrained = remesh(grid, {4, 1.f, 0});
   CHECK(constrained && !constrained->reached_target && constrained->mesh.isWatertight());
   CHECK(!remesh(grid, {0}));
   grid.values.front() = 0;
   CHECK(!remesh(grid, {100}));
   grid.values.pop_back();
   CHECK(!remesh(grid, {100}));
}

TEST_CASE(remeshGridAlignedSphereThinShellAndTorus)
{
   for (int shape = 0; shape < 3; shape++)
   {
      auto g = fixtureGrid(0, 0.5f, 0);
      size_t index = 0;
      for (int z = 0; z < g.size.z; z++)
      {
         for (int y = 0; y < g.size.y; y++)
         {
            for (int x = 0; x < g.size.x; x++)
            {
               const auto p = g.origin + g.cell_size * glm::vec3(x, y, z);
               const float r = glm::length(p);
               const float torus = glm::length(glm::vec2(glm::length(glm::vec2(p)) - 6.13f, p.z)) - 1.83f;
               g.values[index++] = shape == 0 ? r - 8.f : shape == 1 ? std::abs(r - 7.63f) - 0.66f : torus;
            }
         }
      }
      const auto original = polygonize(g);
      const auto result = remesh(g, {original.triangleCount() / 2});
      CHECK(result && result->mesh.isWatertight());
      if (!result)
      {
         continue;
      }
      const auto& mesh = result->mesh;
      CHECK(pairTriangles(mesh).has_value());
      CHECK(std::abs(mesh.volume() / original.volume() - 1) < 0.05);
      const auto euler = static_cast<int64_t>(mesh.positions.size()) - static_cast<int64_t>(mesh.triangleCount() / 2);
      CHECK(euler == (shape == 0 ? 2 : shape == 1 ? 4 : 0));
      if (shape == 1)
      {
         for (size_t i = 0; i < mesh.indices.size(); i += 3)
         {
            const auto inner = [&](size_t k) { return glm::length(mesh.positions[mesh.indices[i + k]]) < 7.63f; };
            CHECK(inner(0) == inner(1) && inner(1) == inner(2));
         }
      }
   }
}

TEST_CASE(remeshNearZeroCrossingsAtFloatPrecision)
{
   auto grid = fixtureGrid(0, 1, 0);
   for (auto& d : grid.values)
   {
      d += 0.13f;
      if (std::abs(d) < 1e-5f)
      {
         d = 1e-9f;
      }
   }
   CHECK(std::count(grid.values.begin(), grid.values.end(), 0.f) == 0);
   CHECK(!pairTriangles(polygonize(grid)));
   const auto result = remesh(grid, {4000});
   CHECK(result && result->mesh.isWatertight() && pairTriangles(result->mesh));
}

TEST_CASE(remeshHonoursCancellationAndValidatesSource)
{
   auto grid = fixtureGrid(0, 1.f, 0);
   StopSource stop;
   stop.requestStop();
   auto cancelled = remesh(grid, {500}, polygonize(grid), stop.token());
   CHECK(!cancelled && cancelled.error() == "Cancelled");
   Mesh invalid;
   invalid.indices = {0, 1, 2};
   CHECK(!remesh(grid, {500}, invalid));
}

TEST_CASE(adaptiveDissolvesFlatVerticesBelowBudget)
{
   Mesh cube;
   for (int z : {-1, 1})
   {
      for (int y : {-1, 1})
      {
         for (int x : {-1, 1})
         {
            cube.positions.emplace_back(x * 6.f, y * 5.f, z * 4.f);
         }
      }
   }
   for (auto ring :
        std::array<std::array<uint32_t, 4>, 6>{{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {1, 3, 7, 5}, {3, 2, 6, 7}, {2, 0, 4, 6}}})
   {
      auto id = static_cast<uint32_t>(cube.positions.size());
      cube.positions.push_back((cube.positions[ring[0]] + cube.positions[ring[2]]) * 0.5f);
      for (int j = 0; j < 4; j++)
      {
         cube.indices.insert(cube.indices.end(), {ring[j], ring[(j + 1) % 4], id});
      }
   }
   auto grid = fixtureGrid(0, 1, 0);
   for (int z = 0; z < 25; z++)
   {
      for (int y = 0; y < 25; y++)
      {
         for (int x = 0; x < 25; x++)
         {
            const auto d = glm::abs(glm::vec3(x, y, z) - 12.f) - glm::vec3(6, 5, 4);
            grid.values[(z * 25 + y) * 25 + x] = std::max({d.x, d.y, d.z});
         }
      }
   }
   auto result = remesh(grid, {50000, 40, 0, 0.1f}, cube);
   CHECK(result && result->mesh.isWatertight());
   if (result)
   {
      CHECK(result->mesh.positions.size() == 8);
      CHECK(result->mesh.triangleCount() == 12);
      CHECK(result->mesh.volume() == cube.volume());
   }
}

TEST_CASE(flowAlignedPairingPreservesCreasesAndCoverage)
{
   Mesh fold{{{0, 0, 0}, {1, 0, 0}, {1, 1, 0.3f}, {0, 1, 0}}, {0, 1, 2, 0, 2, 3}};
   auto hard = pairTriangles(fold, Pairing::FlowAligned, 5);
   auto soft = pairTriangles(fold, Pairing::FlowAligned, 40);
   CHECK(hard && hard->faces.size() == 2);
   CHECK(soft && soft->faces.size() == 1);
   for (int shape = 0; shape < 3; shape++)
   {
      auto grid = fixtureGrid(shape, 1.f, 0.15f);
      auto original = polygonize(grid);
      auto result = remesh(grid, {1000, 40, 1, 0.25f, true}, original);
      CHECK(result && result->mesh.isWatertight());
      if (!result)
      {
         continue;
      }
      auto flow = pairTriangles(result->mesh, Pairing::FlowAligned);
      auto repeated = pairTriangles(result->mesh, Pairing::FlowAligned);
      CHECK(flow && repeated && flow->faces == repeated->faces);
      CHECK(flow && flow->positions == result->mesh.positions);
      CHECK(flow && oriented(flow->triangulate()) == oriented(result->mesh));
      CHECK(std::abs(result->mesh.volume() / original.volume() - 1) < 0.05);
      CHECK(result->mesh.triangleCount() < original.triangleCount());
      if (flow)
      {
         if (shape == 2)
         {
            CHECK(wrapsBore(*flow, 5.31f, grid.cell_size));
            CHECK(wrapsBore(*flow, -5.31f, grid.cell_size));
         }
         report(*flow, shape, 1, 0.15f, "flow");
      }
   }
}

// An opening gets a row of quads along its rim on the face around it,
// instead of a fan of triangles from the rim into the panel.
// Reduction leaves fans: vertices where many long triangles meet. Evening out
// the surface must remove most of them without changing the triangle count
// or opening the surface.
TEST_CASE(regularizeSurfaceRemovesFans)
{
   const auto grid = fixtureGrid(2, 0.5f, 0.15f);
   auto result = remesh(grid, {1500, 40, 0, 0.1f, false});
   CHECK(result.has_value());
   if (!result)
   {
      return;
   }
   auto mesh = result->mesh;
   auto fans = [](const Mesh& m)
   {
      std::vector<int> degree(m.positions.size());
      for (auto i : m.indices)
      {
         ++degree[i];
      }
      return std::ranges::count_if(degree, [](int d) { return d >= 9; });
   };
   const auto before = fans(mesh);
   const auto count = mesh.triangleCount();
   regularizeSurface(mesh, grid, {}, {40.f, 0.1f});
   CHECK(mesh.isWatertight());
   CHECK(mesh.triangleCount() == count);
   CHECK(before > 0 && fans(mesh) * 2 <= before);
}

// A curved surface becomes a grid of quads along a smooth cross field.
// Before, quads only formed where two reduced triangles happened to make one.
TEST_CASE(fieldRemeshPairsTheSurfaceIntoQuads)
{
   const auto grid = fixtureGrid(0, 0.5f, 0.15f);
   auto result = remesh(grid, {2000, 40, 0, 0.1f, false});
   CHECK(result.has_value());
   if (!result)
   {
      return;
   }
   auto mesh = result->mesh;
   auto quadShare = [](const Mesh& m)
   {
      const auto flow = pairTriangles(m, Pairing::FlowAligned);
      const auto quads = flow ? std::ranges::count_if(flow->faces, [](const PolygonFace& f) { return f.quad(); }) : 0;
      return 2.f * float(quads) / float(m.triangleCount());
   };
   const float before = quadShare(mesh);
   const auto count = mesh.triangleCount();
   remeshAlongField(mesh, grid, {}, {40.f, 0.1f, count});
   const float after = quadShare(mesh);
   std::printf("field remesh: %zu -> %zu triangles, quads %.2f -> %.2f\n", count, mesh.triangleCount(), before, after);
   CHECK(mesh.isWatertight());
   CHECK(mesh.triangleCount() <= count);
   CHECK(after > before + 0.1f);
}

TEST_CASE(flowAlignedPairingRunsQuadRowsAroundOpenings)
{
   auto grid = fixtureGrid(2, 0.5f, 0.15f);
   // Sharp rims as the editor samples them: exact crossings and normals.
   const auto sampled = contourField(grid, [](const glm::vec3& p) { return distanceToFixture(2, p); });
   auto result = remesh(grid, {3000, 40, 2, 0.1f, true}, sampled);
   CHECK(result && result->mesh.isWatertight());
   if (!result)
   {
      return;
   }
   auto flow = pairTriangles(result->mesh, Pairing::FlowAligned);
   CHECK(flow.has_value());
   if (!flow)
   {
      return;
   }
   const auto& p = flow->positions;
   const float top = 5.31f;
   auto onRim = [&](glm::vec3 q) { return std::abs(glm::length(glm::vec2(q)) - 2.37f) < 0.2f && std::abs(q.z - top) < 0.2f; };
   int rim = 0, quads = 0;
   for (const auto& face : flow->faces)
   {
      const auto& v = face.corners;
      const int count = face.quad() ? 4 : 3;
      const auto normal = glm::normalize(glm::cross(p[v[1]] - p[v[0]], p[v[2]] - p[v[0]]));
      if (normal.z < 0.9f)
      {
         continue;
      }
      for (int j = 0; j < count; ++j)
      {
         if (onRim(p[v[j]]) && onRim(p[v[(j + 1) % count]]))
         {
            ++rim;
            quads += face.quad();
         }
      }
   }
   // Without the rows only about one rim edge in ten has a quad on it. The exact share depends on floating point
   // rounding (it differs between x64 and ARM), so the check asks for a clear majority, not a near-perfect ring.
   std::printf("rim edges %d, on quads %d\n", rim, quads);
   CHECK(rim >= 8);
   CHECK(quads * 2 >= rim);
}

TEST_CASE(flowAlignedPairingLimitsFansOnRoundedPanels)
{
   const auto grid = fixtureGrid(1, 1.f, 0.15f);
   auto reduced = remesh(grid, {3000, 40, 1, 0.25f, true});
   CHECK(reduced && reduced->mesh.isWatertight());
   if (!reduced)
   {
      return;
   }
   const auto& mesh = reduced->mesh;
   std::vector<int> degree(mesh.positions.size());
   size_t thin = 0;
   for (size_t t = 0; t < mesh.indices.size(); t += 3)
   {
      const auto* v = mesh.indices.data() + t;
      for (int i = 0; i < 3; i++)
      {
         ++degree[v[i]];
      }
      auto a = mesh.positions[v[0]], b = mesh.positions[v[1]], c = mesh.positions[v[2]];
      const float longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
      const float area2 = glm::length(glm::cross(b - a, c - a));
      if (longest * longest > 10 * area2)
      {
         ++thin;
      }
   }
   std::printf(
      "rounded panel: %zu triangles, %zu thin, maximum degree %d\n",
      mesh.triangleCount(),
      thin,
      *std::max_element(degree.begin(), degree.end())
   );
   CHECK(*std::max_element(degree.begin(), degree.end()) <= 12);
   CHECK(thin * 20 < mesh.triangleCount());
}

TEST_CASE(flowAlignedPairingGradesSpacingOnMirroredGrips)
{
   auto grid = fixtureGrid(0, 0.75f, 0.15f);
   size_t index = 0;
   for (int z = 0; z < grid.size.z; z++)
   {
      for (int y = 0; y < grid.size.y; y++)
      {
         for (int x = 0; x < grid.size.x; x++)
         {
            const auto p = grid.origin + grid.cell_size * glm::vec3(x, y, z);
            const auto q = glm::abs(glm::vec3(std::abs(p.x) - 5.8f, p.y, p.z)) - glm::vec3(1.25f, 6.f, 1.f);
            grid.values[index++] = glm::length(glm::max(q, 0.f)) + std::min(0.f, std::max({q.x, q.y, q.z})) - 2.65f;
         }
      }
   }
   const auto source = polygonize(grid);
   auto reduced = remesh(grid, {3600, 40, 2, 0.25f, true}, source);
   CHECK(reduced && reduced->mesh.isWatertight());
   if (!reduced)
   {
      return;
   }
   CHECK(std::abs(reduced->mesh.volume() / source.volume() - 1) < 0.05);
   const auto paired = pairTriangles(reduced->mesh, Pairing::FlowAligned);
   CHECK(paired.has_value());
   if (!paired)
   {
      return;
   }
   std::map<std::pair<uint32_t, uint32_t>, std::pair<double, bool>> edges;
   std::array<std::vector<double>, 2> ratios;
   for (const auto& f : paired->faces)
   {
      const auto& v = f.corners;
      const auto& p = paired->positions;
      const auto area = [&](int a, int b) { return glm::length(glm::cross(p[v[a]] - p[v[0]], p[v[b]] - p[v[0]])); };
      const double size = area(1, 2) + (f.quad() ? area(2, 3) : 0);
      CHECK(size > 0);
      const int count = f.quad() ? 4 : 3;
      for (int i = 0; i < count; i++)
      {
         const auto a = v[i], b = v[(i + 1) % count];
         CHECK((p[a].x > 0) == (p[b].x > 0));
         auto [it, added] = edges.emplace(std::minmax(a, b), std::pair{size, f.quad()});
         if (!added && it->second.second != f.quad())
         {
            const double other = it->second.first;
            ratios[p[a].x > 0].push_back(std::max(size, other) / std::min(size, other));
         }
      }
   }
   // Use polygon edges only. Hidden diagonals can mask a break in a row.
   std::vector<std::vector<glm::vec3>> directions(paired->positions.size());
   for (const auto& entry : edges)
   {
      const auto [a, b] = entry.first;
      const auto u = glm::normalize(paired->positions[a] - paired->positions[b]);
      directions[a].push_back(u);
      directions[b].push_back(-u);
   }
   std::array<std::vector<float>, 2> turns;
   for (size_t i = 0; i < directions.size(); ++i)
   {
      for (auto u : directions[i])
      {
         float best = 1;
         for (auto v : directions[i])
         {
            best = std::min(best, glm::dot(u, v));
         }
         turns[paired->positions[i].x > 0].push_back(glm::degrees(std::acos(std::clamp(-best, -1.f, 1.f))));
      }
   }
   for (auto& side : turns)
   {
      CHECK(!side.empty());
      if (side.empty())
      {
         continue;
      }
      std::sort(side.begin(), side.end());
      std::printf("grip median turn %.3f degrees\n", side[side.size() / 2]);
      CHECK(side[side.size() / 2] < 16.f);
   }
   for (auto& side : ratios)
   {
      CHECK(!side.empty());
      if (side.empty())
      {
         continue;
      }
      std::sort(side.begin(), side.end());
      const double p95 = side[(side.size() * 95 - 1) / 100];
      std::printf("grip mixed ratio p95 %.3f\n", p95);
      CHECK(p95 < 6.);
   }
}

// Thin as the quality report counts them: the longest edge is more than ten
// times the height across it.
size_t thinTriangles(const Mesh& mesh)
{
   size_t thin = 0;
   for (size_t t = 0; t < mesh.indices.size(); t += 3)
   {
      const auto* v = mesh.indices.data() + t;
      const auto a = mesh.positions[v[0]], b = mesh.positions[v[1]], c = mesh.positions[v[2]];
      const float longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
      thin += longest * longest > 10 * glm::length(glm::cross(b - a, c - a));
   }
   return thin;
}

// Where the field-aligned grid meets the rows around an opening and its
// feature lines, relaxation left thin triangles (143 of 3,920 on this box with
// a bore); flow-aligned pairing turns or merges them away without opening the surface.
TEST_CASE(flowAlignedPairingRemovesThinTriangles)
{
   const auto grid = fixtureGrid(2, 0.6f, 0.15f);
   const auto source = polygonize(grid);
   auto result = remesh(grid, {4000, 40, 2, 0.25f, true}, source);
   CHECK(result && result->mesh.isWatertight());
   if (!result)
   {
      return;
   }
   const size_t thin = thinTriangles(result->mesh);
   std::printf("bored box: %zu triangles, %zu thin\n", result->mesh.triangleCount(), thin);
   CHECK(std::abs(result->mesh.volume() / source.volume() - 1) < 0.02);
   CHECK(thin * 100 < result->mesh.triangleCount());
}

TEST_CASE(runtimeBudgetIsACeiling)
{
   const auto grid = fixtureGrid(1, 1.f, 0.15f);
   auto mesh = polygonize(grid);
   const auto count = mesh.triangleCount();
   auto unchanged = reduceToBudget(mesh, count + 100, 40.f);
   CHECK(unchanged && *unchanged == count);
   for (size_t budget : {1001, 500, 200})
   {
      auto fit = reduceToBudget(mesh, budget, 40.f);
      CHECK(fit && *fit <= budget && *fit == mesh.triangleCount());
      CHECK(mesh.isWatertight() && mesh.volume() > 0);
      auto paired = pairTriangles(mesh, Pairing::FlowAligned);
      CHECK(paired && paired->triangulate().triangleCount() <= budget);
   }
   CHECK(!reduceToBudget(mesh, 3, 40.f));
   StopSource stop;
   stop.requestStop();
   CHECK(!reduceToBudget(mesh, 50, 40.f, stop.token()));
   mesh.indices[0] = static_cast<uint32_t>(mesh.positions.size());
   CHECK(!reduceToBudget(mesh, 100, 40.f));
}

TEST_CASE(quadRemeshGivesClosedEvenQuads)
{
   // The rounded box with a bore: flat faces, rounded edges and an opening, as on a device case.
   const auto grid = fixtureGrid(2, 0.4f, 0.15f);
   const auto source = polygonize(grid);
   constexpr size_t budget = 3000;
   const auto mesh = quadRemesh(source, grid, {budget, 40.f, 2});
   CHECK(mesh.has_value());
   if (!mesh)
   {
      return;
   }
   const auto triangles = mesh->triangulate();
   CHECK(triangles.isWatertight() && (triangles.volume() > 0));
   CHECK((triangles.triangleCount() <= budget) && (triangles.triangleCount() > budget * 3 / 4));
   const auto quads = std::ranges::count_if(mesh->faces, [](const auto& face) { return face.quad(); });
   CHECK(quads * 10 >= static_cast<long long>(mesh->faces.size()) * 9);
   size_t slivers = 0;
   for (size_t t = 0; t < triangles.triangleCount(); ++t)
   {
      const auto* v = triangles.indices.data() + 3 * t;
      slivers += isSliver(triangles.positions[v[0]], triangles.positions[v[1]], triangles.positions[v[2]]) ? 1 : 0;
   }
   CHECK(slivers * 100 <= triangles.triangleCount());
   CHECK(wrapsBore(*mesh, 0.f, 0.6f));
}

namespace
{
float strapSmooth(float edge0, float edge1, float x)
{
   const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
   return t * t * (3.0f - 2.0f * t);
}

// The watch strap of examples/wristwatch.isoform in its own frame, after library/primitives/watch_strap.glsl
// (without the seam threads): an upright loop with the case opening at the top and a flat cap on each end.
float strapDistance(glm::vec3 p)
{
   constexpr float width = 200, narrow = 160, reach = 275, drop = 235, thickness = 20;
   const glm::vec2 q(p.y, p.z + drop);
   const glm::vec2 axes(reach, drop);
   const float k = glm::length(q / axes);
   const float middle = k * (k - 1.0f) / std::max(glm::length(q / (axes * axes)), 1e-4f);
   const float up = std::clamp(q.y / drop, -1.0f, 1.0f);
   const float x = std::abs(p.x);
   const float half_width = 0.5f * glm::mix(narrow, width, strapSmooth(-0.8f, 0.7f, up));
   const float rim = std::clamp((half_width - x) / (0.34f * half_width), 0.0f, 1.0f);
   const float pad = thickness * glm::mix(0.62f, 0.8f + 0.45f * strapSmooth(-0.2f, 0.8f, up), strapSmooth(0.15f, 1.0f, rim));
   const glm::vec2 w = glm::vec2(x - half_width, std::abs(middle - 0.5f * (pad - thickness * 0.62f)) - 0.5f * pad) + 0.16f * thickness;
   float d = std::min(std::max(w.x, w.y), 0.0f) + glm::length(glm::max(w, glm::vec2(0.0f))) - 0.16f * thickness;
   const float opening = std::min(0.7f * (0.68f * reach - glm::length(glm::vec2(p.x, p.y))), q.y);
   d = std::max(d, opening);
   const float flat_top = q.y - 0.77f * drop;
   const float soft = 0.4f * thickness;
   const float h = std::max(soft - std::abs(d - flat_top), 0.0f) / soft;
   d = std::max(d, flat_top) + 0.25f * h * h * soft;
   return 0.65f * d;
}

// Corners where the hard edges leaving them turn sharply: a zigzag notch in a rim that should run straight.
size_t sharpCreaseTurns(const Mesh& mesh, float crease_degrees, float turn_degrees)
{
   std::map<std::pair<uint32_t, uint32_t>, std::vector<glm::vec3>> normals;
   for (size_t t = 0; t < mesh.triangleCount(); ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      const auto& p = mesh.positions;
      const glm::vec3 n = glm::normalize(glm::cross(p[v[1]] - p[v[0]], p[v[2]] - p[v[0]]));
      for (int i = 0; i < 3; ++i)
      {
         normals[std::minmax(v[i], v[(i + 1) % 3])].push_back(n);
      }
   }
   std::map<uint32_t, std::vector<uint32_t>> hard;
   for (const auto& [edge, faces] : normals)
   {
      if ((faces.size() == 2) && (glm::dot(faces[0], faces[1]) < std::cos(glm::radians(crease_degrees))))
      {
         hard[edge.first].push_back(edge.second);
         hard[edge.second].push_back(edge.first);
      }
   }
   size_t turns = 0;
   for (const auto& [corner, ends] : hard)
   {
      if (ends.size() != 2)
      {
         continue;
      }
      const glm::vec3 a = glm::normalize(mesh.positions[ends[0]] - mesh.positions[corner]);
      const glm::vec3 b = glm::normalize(mesh.positions[ends[1]] - mesh.positions[corner]);
      const float angle = glm::degrees(std::acos(std::clamp(glm::dot(a, b), -1.0f, 1.0f)));
      turns += (180.0f - angle > turn_degrees) ? 1 : 0;
   }
   return turns;
}
}  // namespace

TEST_CASE(quadRemeshKeepsStrapEdgesStraight)
{
   DistanceGrid grid;
   grid.cell_size = 4.0f;
   grid.origin = glm::vec3(-130.0f, -320.0f, -520.0f);
   grid.size = glm::ivec3(66, 161, 146);
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            grid.values.push_back(strapDistance(grid.origin + grid.cell_size * glm::vec3(x, y, z)));
         }
      }
   }
   const auto source = contourField(grid, strapDistance);
   const auto mesh = quadRemesh(source, grid, {3000, 40.f, 2});
   CHECK(mesh.has_value());
   if (!mesh)
   {
      return;
   }
   const auto turns = sharpCreaseTurns(mesh->triangulate(), 40.f, 30.f);
   CHECK(turns == 0);
}
