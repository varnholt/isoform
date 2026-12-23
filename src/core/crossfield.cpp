#include "core/crossfield.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <glm/glm.hpp>

namespace
{
using V = glm::vec3;

V tangent(V v, V n)
{
   v -= n * glm::dot(n, v);
   const float length = glm::length(v);
   return length > 1e-12f ? v / length : V(0);
}

// The two of the four directions at each vertex that agree best.
std::pair<V, V> matchDirections(V q0, V n0, V q1, V n1)
{
   const V a[2] = {q0, glm::cross(n0, q0)};
   const V b[2] = {q1, glm::cross(n1, q1)};
   float best = -1;
   int bi = 0, bj = 0;
   for (int i = 0; i < 2; ++i)
   {
      for (int j = 0; j < 2; ++j)
      {
         const float s = std::abs(glm::dot(a[i], b[j]));
         if (s > best)
         {
            best = s;
            bi = i;
            bj = j;
         }
      }
   }
   return {a[bi], glm::dot(a[bi], b[bj]) < 0 ? -b[bj] : b[bj]};
}

// The point on both tangent planes closest to the middle of the two vertices.
V middlePoint(V p0, V n0, V p1, V n1)
{
   const float n0p0 = glm::dot(n0, p0), n0p1 = glm::dot(n0, p1), n1p0 = glm::dot(n1, p0), n1p1 = glm::dot(n1, p1);
   const float n0n1 = glm::dot(n0, n1);
   const float denominator = 1.f / (1.f - n0n1 * n0n1 + 1e-4f);
   const float lambda0 = 2 * (n0p1 - n0p0 - n0n1 * (n1p0 - n1p1)) * denominator;
   const float lambda1 = 2 * (n1p0 - n1p1 - n0n1 * (n0p1 - n0p0)) * denominator;
   return 0.5f * (p0 + p1) - 0.25f * (n0 * lambda0 + n1 * lambda1);
}

template <typename Round>
V snap(V origin, V q, V n, V point, float h, Round round)
{
   const V t = glm::cross(n, q);
   const V d = point - origin;
   return origin + q * (round(glm::dot(q, d) / h) * h) + t * (round(glm::dot(t, d) / h) * h);
}

// The lattice points of two vertices that lie closest to each other near their middle.
std::pair<V, V> matchLattices(V p0, V n0, V q0, V o0, V p1, V n1, V q1, V o1, float h)
{
   const V t0 = glm::cross(n0, q0), t1 = glm::cross(n1, q1);
   const V middle = middlePoint(p0, n0, p1, n1);
   auto floor = [](float x) { return std::floor(x); };
   const V a = snap(o0, q0, n0, middle, h, floor), b = snap(o1, q1, n1, middle, h, floor);
   float best = INFINITY;
   std::pair<V, V> result{a, b};
   for (int i = 0; i < 4; ++i)
   {
      const V ai = a + (q0 * float(i & 1) + t0 * float(i >> 1)) * h;
      for (int j = 0; j < 4; ++j)
      {
         const V bj = b + (q1 * float(j & 1) + t1 * float(j >> 1)) * h;
         const float d = glm::dot(ai - bj, ai - bj);
         if (d < best)
         {
            best = d;
            result = {ai, bj};
         }
      }
   }
   return result;
}

float roundHalf(float x)
{
   return std::floor(x + 0.5f);
}
}  // namespace

namespace
{
// One level of the hierarchy: the vertices of the level below merged in pairs.
struct Level
{
   std::vector<V> positions, normals;
   std::vector<std::vector<uint32_t>> neighbours;
   std::vector<bool> active, constrained;
   std::vector<V> directions, origins;
   std::vector<float> scale;
   std::vector<uint32_t> parent;  // index in the next coarser level
};

Level fromField(const CrossField& field)
{
   return {field.positions, field.normals, field.neighbours, field.active, field.constrained, field.directions, {}, field.scale, {}};
}

// Merges neighbouring vertices in pairs, flattest pairs first.
Level coarsen(Level& fine)
{
   const size_t count = fine.positions.size();
   struct Candidate
   {
      float score;
      uint32_t a, b;
   };
   std::vector<Candidate> candidates;
   for (uint32_t a = 0; a < count; ++a)
   {
      for (uint32_t b : fine.neighbours[a])
      {
         if (a < b && fine.active[a] && fine.active[b])
         {
            candidates.push_back({glm::dot(fine.normals[a], fine.normals[b]), a, b});
         }
      }
   }
   std::ranges::sort(candidates, [](const Candidate& x, const Candidate& y) { return x.score > y.score; });
   Level coarse;
   fine.parent.assign(count, UINT32_MAX);
   auto add = [&](std::initializer_list<uint32_t> children)
   {
      const auto id = uint32_t(coarse.positions.size());
      V position(0), normal(0), direction(0);
      float scale = 0;
      bool active = false, constrained = false;
      for (uint32_t c : children)
      {
         fine.parent[c] = id;
         position += fine.positions[c];
         normal += fine.normals[c];
         scale += fine.scale[c];
         active = active || fine.active[c];
         if (fine.constrained[c] && !constrained)
         {
            constrained = true;
            direction = fine.directions[c];
         }
      }
      const auto n = float(children.size());
      coarse.positions.push_back(position / n);
      coarse.normals.push_back(glm::length(normal) > 0 ? glm::normalize(normal) : fine.normals[*children.begin()]);
      coarse.scale.push_back(scale / n);
      coarse.active.push_back(active);
      coarse.constrained.push_back(constrained);
      coarse.directions.push_back(constrained ? tangent(direction, coarse.normals.back()) : V(0));
   };
   for (const auto& c : candidates)
   {
      if (fine.parent[c.a] == UINT32_MAX && fine.parent[c.b] == UINT32_MAX)
      {
         add({c.a, c.b});
      }
   }
   for (uint32_t a = 0; a < count; ++a)
   {
      if (fine.parent[a] == UINT32_MAX)
      {
         add({a});
      }
   }
   coarse.neighbours.resize(coarse.positions.size());
   for (uint32_t a = 0; a < count; ++a)
   {
      auto& list = coarse.neighbours[fine.parent[a]];
      for (uint32_t b : fine.neighbours[a])
      {
         const uint32_t pb = fine.parent[b];
         if (pb != fine.parent[a] && std::ranges::find(list, pb) == list.end())
         {
            list.push_back(pb);
         }
      }
   }
   return coarse;
}

// Starting directions where nothing is known: spread from the constraints.
void spreadDirections(Level& level)
{
   const size_t count = level.positions.size();
   std::vector<bool> set(count);
   std::deque<uint32_t> queue;
   for (uint32_t i = 0; i < count; ++i)
   {
      if (level.active[i] && level.constrained[i])
      {
         set[i] = true;
         queue.push_back(i);
      }
   }
   for (uint32_t start = 0; start <= count; ++start)
   {
      while (!queue.empty())
      {
         const uint32_t i = queue.front();
         queue.pop_front();
         for (uint32_t j : level.neighbours[i])
         {
            if (!level.active[j] || set[j])
            {
               continue;
            }
            const V q = tangent(level.directions[i], level.normals[j]);
            level.directions[j] = glm::length(q) > 0 ? q : tangent(V(1, 0, 0), level.normals[j]);
            set[j] = true;
            queue.push_back(j);
         }
      }
      if (start < count && level.active[start] && !set[start])
      {
         // A part without constraints starts from any tangent direction.
         const V n = level.normals[start];
         level.directions[start] = tangent(std::abs(n.x) < 0.9f ? V(1, 0, 0) : V(0, 1, 0), n);
         set[start] = true;
         queue.push_back(start);
      }
   }
}

void smoothDirectionsAt(Level& level, int iterations)
{
   for (int pass = 0; pass < iterations; ++pass)
   {
      for (uint32_t i = 0; i < level.positions.size(); ++i)
      {
         if (!level.active[i] || level.constrained[i])
         {
            continue;
         }
         const V n = level.normals[i];
         V q = level.directions[i];
         float weight = 0;
         for (uint32_t j : level.neighbours[i])
         {
            if (!level.active[j])
            {
               continue;
            }
            const auto [a, b] = matchDirections(q, n, level.directions[j], level.normals[j]);
            const V sum = tangent(a * weight + b, n);
            q = glm::length(sum) > 0 ? sum : a;
            weight += 1;
         }
         level.directions[i] = q;
      }
   }
}

void smoothLatticeAt(Level& level, int iterations)
{
   for (int pass = 0; pass < iterations; ++pass)
   {
      for (uint32_t i = 0; i < level.positions.size(); ++i)
      {
         if (!level.active[i])
         {
            continue;
         }
         const V p = level.positions[i], n = level.normals[i], q = level.directions[i];
         const float h = level.scale[i];
         V sum = level.origins[i];
         float weight = 0;
         for (uint32_t j : level.neighbours[i])
         {
            if (!level.active[j])
            {
               continue;
            }
            const auto [a, b] = matchLattices(p, n, q, sum, level.positions[j], level.normals[j], level.directions[j], level.origins[j], h);
            sum = (a * weight + b) / (weight + 1);
            weight += 1;
            sum -= n * glm::dot(n, sum - p);
         }
         if (level.constrained[i])
         {
            // Keep the lattice line along the constraint through the vertex.
            const V t = glm::cross(n, q);
            sum += t * glm::dot(t, p - sum);
         }
         level.origins[i] = snap(sum, q, n, p, h, roundHalf);
      }
   }
}
}  // namespace

void CrossField::smooth(int iterations)
{
   std::vector<Level> levels{fromField(*this)};
   levels[0].directions.resize(positions.size(), V(0));
   levels[0].constrained.resize(positions.size(), false);
   while (levels.back().positions.size() > 64 && levels.size() < 20)
   {
      auto coarse = coarsen(levels.back());
      if (coarse.positions.size() * 10 > levels.back().positions.size() * 9)
      {
         break;
      }
      levels.push_back(std::move(coarse));
   }
   // Directions, coarse to fine: a child starts from its parent.
   spreadDirections(levels.back());
   for (size_t l = levels.size(); l-- > 0;)
   {
      auto& level = levels[l];
      if (l + 1 < levels.size())
      {
         const auto& coarse = levels[l + 1];
         for (uint32_t i = 0; i < level.positions.size(); ++i)
         {
            if (!level.constrained[i])
            {
               const V q = tangent(coarse.directions[level.parent[i]], level.normals[i]);
               level.directions[i] = glm::length(q) > 0 ? q : tangent(V(1, 0, 0), level.normals[i]);
            }
         }
      }
      smoothDirectionsAt(level, iterations);
   }
   // Lattices the same way, keeping the parent's lattice origin.
   levels.back().origins = levels.back().positions;
   for (size_t l = levels.size(); l-- > 0;)
   {
      auto& level = levels[l];
      if (l + 1 < levels.size())
      {
         const auto& coarse = levels[l + 1];
         level.origins.resize(level.positions.size());
         for (uint32_t i = 0; i < level.positions.size(); ++i)
         {
            const V o = coarse.origins[level.parent[i]], n = level.normals[i], p = level.positions[i];
            level.origins[i] = o - n * glm::dot(n, o - p);
         }
      }
      smoothLatticeAt(level, iterations);
   }
   directions = std::move(levels[0].directions);
   origins = std::move(levels[0].origins);
}

glm::vec3 CrossField::latticePoint(uint32_t i) const
{
   return snap(origins[i], directions[i], normals[i], positions[i], scale[i], roundHalf);
}

std::pair<int, int> CrossField::latticeStep(uint32_t i, uint32_t j) const
{
   const V n = normals[i], q = directions[i];
   const V qj = matchDirections(q, n, directions[j], normals[j]).second;
   const float h = 0.5f * (scale[i] + scale[j]);
   const auto [a, b] = matchLattices(positions[i], n, q, origins[i], positions[j], normals[j], qj, origins[j], h);
   const V pi = snap(origins[i], q, n, positions[i], h, roundHalf);
   const V pj = snap(origins[j], qj, normals[j], positions[j], h, roundHalf) + (a - b);
   const V d = pj - pi;
   return {int(roundHalf(glm::dot(d, q) / h)), int(roundHalf(glm::dot(d, glm::cross(n, q)) / h))};
}
