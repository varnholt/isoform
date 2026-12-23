#include "core/regularize.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <unordered_map>
#include "core/gridsurface.h"

namespace
{
using V = glm::vec3;
using Id = uint32_t;
constexpr int regular = 6;

uint64_t key(Id a, Id b)
{
   return (uint64_t(std::min(a, b)) << 32) | std::max(a, b);
}

float quality(V a, V b, V c)
{
   const auto u = b - a, v = c - b, w = a - c;
   return glm::length(glm::cross(u, v)) / (glm::dot(u, u) + glm::dot(v, v) + glm::dot(w, w));
}

V faceNormal(const Mesh& mesh, size_t t)
{
   const auto* v = mesh.indices.data() + 3 * t;
   const auto& p = mesh.positions;
   return glm::cross(p[v[1]] - p[v[0]], p[v[2]] - p[v[0]]);
}

// Off the surface by more than `limit`, or nothing known there.
bool offSurface(const DistanceGrid& grid, V point, float limit)
{
   const auto sample = sampleGrid(grid, point);
   return !sample || std::abs(sample->value) > limit;
}

// One batch of turns on disjoint triangle pairs, the ones that even out the
// vertex degrees most first.
size_t turnEdges(Mesh& mesh, const DistanceGrid& grid, const std::vector<bool>& fixed, const RegularizeSettings& settings)
{
   const auto& p = mesh.positions;
   const size_t count = mesh.triangleCount();
   std::vector<int> degree(p.size());
   std::unordered_map<uint64_t, std::array<size_t, 2>> edges;
   for (size_t t = 0; t < count; ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      for (int k = 0; k < 3; ++k)
      {
         auto [it, added] = edges.try_emplace(key(v[k], v[(k + 1) % 3]), std::array<size_t, 2>{t, SIZE_MAX});
         if (added)
         {
            ++degree[v[k]];
            ++degree[v[(k + 1) % 3]];
         }
         else
         {
            it->second[1] = t;
         }
      }
   }
   // Only nearly flat pairs: a turn there barely changes the shape.
   const float flat = std::cos(glm::radians(std::min(settings.crease, 20.f)));
   struct Turn
   {
      int gain;
      float quality;
      size_t s, r;
      Id a, b, c, d;
   };
   std::vector<Turn> turns;
   auto square = [](int x) { return x * x; };
   for (const auto& [edge, faces] : edges)
   {
      const auto [s, r] = faces;
      if (r == SIZE_MAX)
      {
         continue;
      }
      // s holds a -> b with c opposite, r holds b -> a with d opposite.
      const auto* u = mesh.indices.data() + 3 * s;
      const auto* w = mesh.indices.data() + 3 * r;
      int k = 0;
      while (key(u[k], u[(k + 1) % 3]) != edge)
      {
         ++k;
      }
      const Id a = u[k], b = u[(k + 1) % 3], c = u[(k + 2) % 3];
      Id d = w[0] != a && w[0] != b ? w[0] : (w[1] != a && w[1] != b ? w[1] : w[2]);
      if ((fixed[a] && fixed[b]) || degree[a] <= 4 || degree[b] <= 4)
      {
         continue;
      }
      const int gain = square(degree[a] - regular) + square(degree[b] - regular) + square(degree[c] - regular) +
                       square(degree[d] - regular) - square(degree[a] - 1 - regular) - square(degree[b] - 1 - regular) -
                       square(degree[c] + 1 - regular) - square(degree[d] + 1 - regular);
      if (gain <= 0)
      {
         continue;
      }
      const V ns = faceNormal(mesh, s), nr = faceNormal(mesh, r);
      if (glm::dot(ns, nr) < flat * glm::length(ns) * glm::length(nr))
      {
         continue;
      }
      const V reference = glm::normalize(ns) + glm::normalize(nr);
      const V left = glm::cross(p[d] - p[c], p[b] - p[c]), right = glm::cross(p[c] - p[d], p[a] - p[d]);
      if (glm::dot(left, reference) <= 0.5f * glm::length(left) || glm::dot(right, reference) <= 0.5f * glm::length(right))
      {
         continue;
      }
      const float before = std::min(quality(p[a], p[b], p[c]), quality(p[b], p[a], p[d]));
      const float after = std::min(quality(p[c], p[d], p[b]), quality(p[d], p[c], p[a]));
      if (after < 0.5f * before || after < 0.05f || offSurface(grid, 0.5f * (p[c] + p[d]), settings.deviation))
      {
         continue;
      }
      turns.push_back({gain, after, s, r, a, b, c, d});
   }
   std::ranges::sort(turns, [](const Turn& x, const Turn& y) { return x.gain != y.gain ? x.gain > y.gain : x.quality > y.quality; });
   std::vector<bool> used(count);
   size_t done = 0;
   for (const auto& turn : turns)
   {
      if (used[turn.s] || used[turn.r] || edges.contains(key(turn.c, turn.d)))
      {
         continue;
      }
      // Degrees may have changed since the turn was scored.
      const int gain = square(degree[turn.a] - regular) + square(degree[turn.b] - regular) + square(degree[turn.c] - regular) +
                       square(degree[turn.d] - regular) - square(degree[turn.a] - 1 - regular) - square(degree[turn.b] - 1 - regular) -
                       square(degree[turn.c] + 1 - regular) - square(degree[turn.d] + 1 - regular);
      if (gain <= 0 || degree[turn.a] <= 4 || degree[turn.b] <= 4)
      {
         continue;
      }
      const std::array<Id, 3> left{turn.c, turn.d, turn.b}, right{turn.d, turn.c, turn.a};
      std::ranges::copy(left, mesh.indices.begin() + 3 * turn.s);
      std::ranges::copy(right, mesh.indices.begin() + 3 * turn.r);
      edges.erase(key(turn.a, turn.b));
      edges[key(turn.c, turn.d)] = {turn.s, turn.r};
      --degree[turn.a];
      --degree[turn.b];
      ++degree[turn.c];
      ++degree[turn.d];
      used[turn.s] = used[turn.r] = true;
      ++done;
   }
   return done;
}

// Move each free vertex half way to the middle of its neighbours, along the
// surface, unless a triangle around it would fold or leave the surface.
size_t moveVertices(Mesh& mesh, const DistanceGrid& grid, const std::vector<bool>& fixed, const RegularizeSettings& settings)
{
   auto& p = mesh.positions;
   const size_t count = mesh.triangleCount();
   std::vector<std::vector<Id>> neighbours(p.size());
   std::vector<std::vector<size_t>> faces(p.size());
   std::vector<bool> feature(p.size());
   std::unordered_map<uint64_t, size_t> first;
   const float crease = std::cos(glm::radians(settings.crease));
   for (size_t t = 0; t < count; ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      for (int k = 0; k < 3; ++k)
      {
         const Id a = v[k], b = v[(k + 1) % 3];
         faces[a].push_back(t);
         neighbours[a].push_back(b);
         auto [it, added] = first.try_emplace(key(a, b), t);
         if (!added)
         {
            const V n = faceNormal(mesh, t), m = faceNormal(mesh, it->second);
            if (glm::dot(n, m) < crease * glm::length(n) * glm::length(m))
            {
               feature[a] = feature[b] = true;
            }
         }
      }
   }
   size_t moved = 0;
   for (Id i = 0; i < p.size(); ++i)
   {
      if (fixed[i] || feature[i] || neighbours[i].empty())
      {
         continue;
      }
      const auto sample = sampleGrid(grid, p[i]);
      if (!sample || glm::length(sample->gradient) < 0.25f)
      {
         continue;
      }
      V middle(0);
      for (Id j : neighbours[i])
      {
         middle += p[j];
      }
      const V delta = middle / float(neighbours[i].size()) - p[i];
      const V n = glm::normalize(sample->gradient);
      const auto target = projectToSurface(grid, p[i] + 0.5f * (delta - n * glm::dot(n, delta)));
      if (!target || glm::distance(*target, p[i]) > 0.5f * grid.cell_size)
      {
         continue;
      }
      const V old = p[i];
      std::vector<V> before;
      for (size_t t : faces[i])
      {
         before.push_back(faceNormal(mesh, t));
      }
      p[i] = *target;
      bool keep = true;
      for (size_t k = 0; k < faces[i].size() && keep; ++k)
      {
         const auto* v = mesh.indices.data() + 3 * faces[i][k];
         const V after = faceNormal(mesh, faces[i][k]);
         keep = glm::dot(after, before[k]) > 0.5f * glm::length(after) * glm::length(before[k]) &&
                !offSurface(grid, (p[v[0]] + p[v[1]] + p[v[2]]) / 3.f, settings.deviation);
      }
      if (keep)
      {
         ++moved;
      }
      else
      {
         p[i] = old;
      }
   }
   return moved;
}
}  // namespace

RegularizeReport regularizeSurface(Mesh& mesh, const DistanceGrid& grid, const std::vector<bool>& fixed, const RegularizeSettings& settings)
{
   RegularizeReport report;
   std::vector<bool> marks = fixed;
   marks.resize(mesh.positions.size(), false);
   const int passes = settings.passes;
   for (int pass = 0; pass < passes; ++pass)
   {
      const size_t turned = turnEdges(mesh, grid, marks, settings);
      report.flips += turned;
      report.moves += moveVertices(mesh, grid, marks, settings);
      if (!turned)
      {
         break;
      }
   }
   return report;
}
