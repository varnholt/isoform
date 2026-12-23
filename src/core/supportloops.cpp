#include "core/supportloops.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <queue>
#include <ranges>
#include <unordered_map>
#include <unordered_set>
#include "core/gridsurface.h"

namespace
{
using V = glm::vec3;
using Id = uint32_t;
using Triangle = std::array<Id, 3>;
constexpr Id none = UINT32_MAX;
constexpr size_t max_fan = 48;

uint64_t key(Id a, Id b)
{
   return (uint64_t(a) << 32) | b;
}

float triangleQuality(V a, V b, V c)
{
   const auto u = b - a, v = c - b, w = a - c;
   return glm::length(glm::cross(u, v)) / (glm::dot(u, u) + glm::dot(v, v) + glm::dot(w, w));
}

// A sliver: the longest edge is more than ten times its altitude.
bool thin(V a, V b, V c)
{
   const float longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
   return longest * longest > 10.f * glm::length(glm::cross(b - a, c - a));
}

// Directed half-edges of a closed triangle mesh.
struct Topology
{
   const Mesh& mesh;
   float threshold;
   std::unordered_map<uint64_t, Id> half;
   std::vector<V> normals;
   std::vector<Id> first;

   Topology(const Mesh& m, float crease) : mesh(m), threshold(std::cos(glm::radians(crease)))
   {
      const auto count = m.triangleCount();
      normals.resize(count);
      first.assign(m.positions.size(), none);
      half.reserve(3 * count);
      for (Id t = 0; t < count; ++t)
      {
         const auto* v = m.indices.data() + 3 * t;
         const auto& p = m.positions;
         normals[t] = glm::normalize(glm::cross(p[v[1]] - p[v[0]], p[v[2]] - p[v[0]]));
         for (int i = 0; i < 3; ++i)
         {
            half[key(v[i], v[(i + 1) % 3])] = t;
            first[v[i]] = t;
         }
      }
   }

   Id face(Id a, Id b) const
   {
      const auto it = half.find(key(a, b));
      return it == half.end() ? none : it->second;
   }

   // The corner that follows b in triangle t.
   Id after(Id t, Id b) const
   {
      const auto* v = mesh.indices.data() + 3 * t;
      for (int i = 0; i < 3; ++i)
      {
         if (v[i] == b)
         {
            return v[(i + 1) % 3];
         }
      }
      return none;
   }

   bool crease(Id a, Id b) const
   {
      const auto f = face(a, b), g = face(b, a);
      return f != none && g != none && glm::dot(normals[f], normals[g]) < threshold;
   }

   // The number of crease edges at the vertex.
   int creases(Id v) const
   {
      const Id start = first[v];
      if (start == none)
      {
         return 0;
      }
      int count = 0;
      Id t = start, a = after(t, v);
      for (size_t step = 0; step <= max_fan; ++step)
      {
         count += crease(v, a);
         const Id b = after(t, a);
         t = face(v, b);
         a = b;
         if (t == start || t == none)
         {
            break;
         }
      }
      return count;
   }

   bool featured(Id v) const
   {
      return creases(v) > 0;
   }

   // A crease edge that leaves the loop and ends right away: a sampling
   // spur, not a feature line that the region must keep.
   bool spur(Id onLoop, Id other) const
   {
      return crease(onLoop, other) && creases(other) == 1;
   }
};

// Closed feature lines. Sampling can leave a short gap in a sharp rim, where
// a corner was cut by a slanted triangle, or a spur branching off it. Trace
// each line from a crease edge by always taking the straightest edge that
// bends the surface by at least half the crease angle, and keep it if it
// closes and is mostly made of crease edges.
std::vector<std::vector<Id>> creaseLoops(const Topology& topology)
{
   const auto& p = topology.mesh.positions;
   const float weak = std::cos(0.5f * std::acos(topology.threshold));
   auto bend = [&](Id a, Id b)
   {
      const auto f = topology.face(a, b), g = topology.face(b, a);
      return (f == none || g == none) ? 1.f : glm::dot(topology.normals[f], topology.normals[g]);
   };
   std::vector<std::vector<Id>> ring(p.size());
   std::vector<uint64_t> seeds;
   for (const auto& [k, t] : topology.half)
   {
      const Id a = Id(k >> 32), b = Id(k & 0xffffffffu);
      ring[a].push_back(b);
      if (a < b && bend(a, b) < topology.threshold)
      {
         seeds.push_back(k);
      }
   }
   // Hash order is not stable. Results must not depend on it.
   std::ranges::sort(seeds);
   for (auto& next : ring)
   {
      std::ranges::sort(next);
   }
   std::unordered_set<uint64_t> used;
   std::vector<std::vector<Id>> loops;
   for (uint64_t seed : seeds)
   {
      if (used.contains(seed))
      {
         continue;
      }
      std::vector<Id> loop{Id(seed >> 32), Id(seed & 0xffffffffu)};
      std::unordered_set<Id> visited(loop.begin(), loop.end());
      bool closed = false;
      while (loop.size() < 4096)
      {
         const Id previous = loop[loop.size() - 2], current = loop.back();
         const V heading = glm::normalize(p[current] - p[previous]);
         Id best = none;
         float straightest = 0.5f;
         for (Id candidate : ring[current])
         {
            const float dihedral = bend(current, candidate);
            if (candidate == previous || dihedral >= weak)
            {
               continue;
            }
            // Prefer real creases over the weaker edges that bridge a gap.
            const float score = glm::dot(heading, glm::normalize(p[candidate] - p[current])) + (dihedral < topology.threshold ? 0.3f : 0.f);
            if (score > straightest)
            {
               straightest = score;
               best = candidate;
            }
         }
         if (best == loop.front())
         {
            closed = true;
            break;
         }
         if (best == none || !visited.insert(best).second)
         {
            break;
         }
         loop.push_back(best);
      }
      if (!closed || loop.size() < 6)
      {
         used.insert(seed);
         continue;
      }
      size_t strong = 0;
      for (size_t i = 0; i < loop.size(); ++i)
      {
         const Id a = loop[i], b = loop[(i + 1) % loop.size()];
         used.insert(key(std::min(a, b), std::max(a, b)));
         strong += bend(a, b) < topology.threshold;
      }
      if (strong * 5 >= loop.size() * 4)
      {
         loops.push_back(std::move(loop));
      }
   }
   return loops;
}

// Euclidean distance from p to the closed polyline.
float distanceToLoop(const std::vector<V>& loop, V p)
{
   float best = INFINITY;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      const V a = loop[i], b = loop[(i + 1) % loop.size()];
      const V ab = b - a;
      const float t = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1e-12f), 0.f, 1.f);
      best = std::min(best, glm::distance(p, a + t * ab));
   }
   return best;
}

struct Region
{
   std::vector<Id> faces;
   std::vector<Id> outer;  //!< boundary away from the loop, in the direction of its half-edges
};

// The triangles left of the loop within `reach` of it. Never crosses a crease
// and never touches the loop from the other side. Returns nothing unless the
// region is a clean ring: one outer cycle and Euler characteristic zero.
std::optional<Region> region(const Mesh& mesh, const Topology& topology, const std::vector<Id>& loop, float reach)
{
   const size_t n = loop.size();
   const auto& p = mesh.positions;
   std::vector<V> rim;
   for (Id v : loop)
   {
      rim.push_back(p[v]);
   }
   std::unordered_set<Id> faces, onLoop(loop.begin(), loop.end());
   std::queue<Id> open;
   for (size_t i = 0; i < n; ++i)
   {
      const Id v = loop[i], next = loop[(i + 1) % n], previous = loop[(i + n - 1) % n];
      Id t = topology.face(v, next), a = next;
      for (size_t step = 0;; ++step)
      {
         if (t == none || step > max_fan)
         {
            return {};
         }
         if (faces.insert(t).second)
         {
            open.push(t);
         }
         const Id b = topology.after(t, a);
         if (b == previous)
         {
            break;
         }
         if (topology.crease(v, b) && !topology.spur(v, b))
         {
            return {};
         }
         a = b;
         t = topology.face(v, b);
      }
   }
   std::unordered_map<Id, float> distance;
   auto near = [&](Id v)
   {
      auto [it, added] = distance.emplace(v, 0.f);
      if (added)
      {
         it->second = distanceToLoop(rim, p[v]);
      }
      return it->second < reach;
   };
   while (!open.empty())
   {
      const Id t = open.front();
      open.pop();
      const auto* v = mesh.indices.data() + 3 * t;
      for (int k = 0; k < 3; ++k)
      {
         const Id a = v[k], b = v[(k + 1) % 3];
         const Id across = topology.face(b, a);
         if (across == none || faces.contains(across) || topology.crease(a, b))
         {
            continue;
         }
         const Id far = topology.after(across, a);
         if (!onLoop.contains(far) && near(far) && near(a) && near(b))
         {
            faces.insert(across);
            open.push(across);
         }
      }
   }
   // Fill notches: a triangle beside the region whose third corner is
   // already part of it would pinch the boundary at that corner.
   for (int pass = 0; pass < 3; ++pass)
   {
      std::unordered_set<Id> used;
      for (Id t : faces)
      {
         used.insert(mesh.indices.begin() + 3 * t, mesh.indices.begin() + 3 * t + 3);
      }
      std::vector<Id> extra;
      for (Id t : faces)
      {
         const auto* v = mesh.indices.data() + 3 * t;
         for (int k = 0; k < 3; ++k)
         {
            const Id across = topology.face(v[(k + 1) % 3], v[k]);
            if (across == none || faces.contains(across) || topology.crease(v[k], v[(k + 1) % 3]))
            {
               continue;
            }
            const Id far = topology.after(across, v[k]);
            if (!onLoop.contains(far) && used.contains(far))
            {
               extra.push_back(across);
            }
         }
      }
      if (extra.empty())
      {
         break;
      }
      faces.insert(extra.begin(), extra.end());
   }
   // Swallow small enclosed islands, so the region stays a ring.
   {
      std::unordered_set<Id> seen;
      std::vector<Id> boundary;
      for (Id t : faces)
      {
         const auto* v = mesh.indices.data() + 3 * t;
         for (int k = 0; k < 3; ++k)
         {
            const Id across = topology.face(v[(k + 1) % 3], v[k]);
            if (across != none && !faces.contains(across) && !onLoop.contains(v[k]))
            {
               boundary.push_back(across);
            }
         }
      }
      std::vector<Id> islands;
      for (Id seed : boundary)
      {
         if (seen.contains(seed))
         {
            continue;
         }
         std::vector<Id> component{seed};
         seen.insert(seed);
         bool smooth = true;
         for (size_t k = 0; k < component.size() && component.size() <= 64; ++k)
         {
            const auto* v = mesh.indices.data() + 3 * component[k];
            for (int e = 0; e < 3; ++e)
            {
               const Id across = topology.face(v[(e + 1) % 3], v[e]);
               smooth = smooth && !topology.crease(v[e], v[(e + 1) % 3]);
               if (across != none && !faces.contains(across) && seen.insert(across).second)
               {
                  component.push_back(across);
               }
            }
         }
         if (smooth && component.size() <= 64)
         {
            islands.insert(islands.end(), component.begin(), component.end());
         }
      }
      for (Id t : islands)
      {
         const auto* v = mesh.indices.data() + 3 * t;
         if (std::any_of(v, v + 3, [&](Id x) { return onLoop.contains(x); }))
         {
            return {};
         }
      }
      faces.insert(islands.begin(), islands.end());
   }
   std::unordered_map<Id, Id> next;
   std::unordered_set<uint64_t> edges;
   std::unordered_set<Id> vertices;
   for (Id t : faces)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      for (int k = 0; k < 3; ++k)
      {
         const Id a = v[k], b = v[(k + 1) % 3];
         vertices.insert(a);
         edges.insert(key(std::min(a, b), std::max(a, b)));
         if (faces.contains(topology.face(b, a)))
         {
            const bool spur = (onLoop.contains(a) && topology.spur(a, b)) || (onLoop.contains(b) && topology.spur(b, a));
            if (topology.crease(a, b) && !spur)
            {
               return {};
            }
            continue;
         }
         if (onLoop.contains(a) && onLoop.contains(b))
         {
            continue;
         }
         if (onLoop.contains(a) || onLoop.contains(b) || !next.emplace(a, b).second)
         {
            return {};
         }
      }
   }
   if (next.size() < 3 || long(vertices.size()) - long(edges.size()) + long(faces.size()) != 0)
   {
      return {};
   }
   Region result;
   const Id start = std::ranges::min(next | std::views::keys);
   for (Id current = start; result.outer.size() <= next.size();)
   {
      result.outer.push_back(current);
      const auto it = next.find(current);
      if (it == next.end())
      {
         return {};
      }
      current = it->second;
      if (current == start)
      {
         break;
      }
   }
   if (result.outer.size() != next.size())
   {
      return {};
   }
   result.faces.assign(faces.begin(), faces.end());
   std::ranges::sort(result.faces);
   return result;
}

float perimeter(const std::vector<V>& chain)
{
   float total = 0;
   for (size_t i = 0; i < chain.size(); ++i)
   {
      total += glm::distance(chain[i], chain[(i + 1) % chain.size()]);
   }
   return total;
}

// Offset a closed chain across the surface to its left by a width per point,
// mitred at corners. `normals` give the surface orientation at each point.
std::optional<std::vector<V>>
offset(const DistanceGrid& grid, const std::vector<V>& chain, const std::vector<V>& normals, const std::vector<float>& widths)
{
   const size_t n = chain.size();
   std::vector<V> result;
   for (size_t i = 0; i < n; ++i)
   {
      const V p = chain[i], next = chain[(i + 1) % n], previous = chain[(i + n - 1) % n];
      const V forward = glm::normalize(next - p), backward = glm::normalize(p - previous);
      const V side = glm::normalize(glm::cross(normals[i], forward + backward));
      const float mitre = std::max(0.5f, glm::dot(side, glm::normalize(glm::cross(normals[i], forward))));
      if (!std::isfinite(side.x) || !std::isfinite(mitre))
      {
         return {};
      }
      const auto point = projectToSurface(grid, p + side * (widths[i] / mitre));
      if (!point)
      {
         return {};
      }
      result.push_back(*point);
   }
   return result;
}

std::vector<V> surfaceNormals(const DistanceGrid& grid, const std::vector<V>& chain)
{
   std::vector<V> result;
   for (const auto& p : chain)
   {
      const auto s = sampleGrid(grid, p);
      result.push_back(s ? glm::normalize(s->gradient) : V(0));
   }
   return result;
}

// Evenly spaced points along a closed chain, starting at its first point.
std::vector<V> resample(const DistanceGrid& grid, const std::vector<V>& chain, size_t count)
{
   const float total = perimeter(chain);
   std::vector<V> result;
   size_t segment = 0;
   float done = 0;
   for (size_t k = 0; k < count; ++k)
   {
      const float target = total * float(k) / float(count);
      for (;;)
      {
         const float length = glm::distance(chain[segment], chain[(segment + 1) % chain.size()]);
         if (done + length >= target || segment + 1 == chain.size())
         {
            const float t = length > 0 ? std::clamp((target - done) / length, 0.f, 1.f) : 0.f;
            const V point = glm::mix(chain[segment], chain[(segment + 1) % chain.size()], t);
            result.push_back(projectToSurface(grid, point).value_or(point));
            break;
         }
         done += length;
         ++segment;
      }
   }
   return result;
}

// `count` evenly spaced points strictly inside an open chain.
std::vector<V> resampleOpen(const DistanceGrid& grid, const std::vector<V>& chain, size_t count)
{
   std::vector<float> at{0};
   for (size_t i = 1; i < chain.size(); ++i)
   {
      at.push_back(at.back() + glm::distance(chain[i - 1], chain[i]));
   }
   std::vector<V> result;
   size_t segment = 0;
   for (size_t k = 1; k <= count; ++k)
   {
      const float target = at.back() * float(k) / float(count + 1);
      while (segment + 2 < chain.size() && at[segment + 1] < target)
      {
         ++segment;
      }
      const float length = at[segment + 1] - at[segment];
      const float t = length > 0 ? std::clamp((target - at[segment]) / length, 0.f, 1.f) : 0.f;
      const V point = glm::mix(chain[segment], chain[segment + 1], t);
      result.push_back(projectToSurface(grid, point).value_or(point));
   }
   return result;
}

// What a triangle of a band between two rows costs: badly shaped ones a lot,
// slivers more, folded ones are not allowed.
float bandCost(const std::vector<V>& p, const std::vector<V>& up, Id a, Id b, Id c)
{
   const float quality = triangleQuality(p[a], p[b], p[c]);
   const V normal = glm::cross(p[b] - p[a], p[c] - p[a]);
   const V reference = up[a] + up[b] + up[c];
   if (quality < 0.02f || glm::dot(normal, reference) <= 0.25f * glm::length(normal) * glm::length(reference))
   {
      return INFINITY;
   }
   const float shape = 0.1443f / quality;
   return shape * shape + (thin(p[a], p[b], p[c]) ? 500.f : 0.f);
}

// Join two closed rows that run in the same direction, the outer one to the
// left of the inner one, with one triangle per edge. Dynamic programming over
// the monotone paths picks well shaped triangles while staying close to an
// even advance in arc length, so the extra edges of the denser row end in
// evenly spread triangles instead of fans. Returns nothing if every path
// folds a triangle over.
std::optional<std::vector<Triangle>> zipperFrom(
   const std::vector<V>& p,
   const std::vector<V>& up,
   const std::vector<Id>& inner,
   std::vector<Id> outer,
   size_t start,
   float& total
)
{
   const size_t n = inner.size(), m = outer.size();
   std::ranges::rotate(outer, outer.begin() + start);
   auto arc = [&](const std::vector<Id>& chain)
   {
      std::vector<float> t{0};
      for (size_t i = 0; i < chain.size(); ++i)
      {
         t.push_back(t.back() + glm::distance(p[chain[i]], p[chain[(i + 1) % chain.size()]]));
      }
      for (auto& value : t)
      {
         value /= t.back();
      }
      return t;
   };
   const auto ta = arc(inner), tb = arc(outer);
   auto cost = [&](Id a, Id b, Id c) { return bandCost(p, up, a, b, c); };
   const size_t width = m + 1;
   std::vector<float> best((n + 1) * width, INFINITY);
   std::vector<char> fromInner((n + 1) * width);
   best[0] = 0;
   const float balance = 4.f * float(n + m);
   for (size_t i = 0; i <= n; ++i)
   {
      for (size_t j = 0; j <= m; ++j)
      {
         const float here = best[i * width + j];
         if (!std::isfinite(here))
         {
            continue;
         }
         const Id a = inner[i % n], b = outer[j % m];
         if (i < n)
         {
            const float skew = ta[i + 1] - tb[j];
            const float value = here + cost(a, inner[(i + 1) % n], b) + balance * skew * skew;
            if (value < best[(i + 1) * width + j])
            {
               best[(i + 1) * width + j] = value;
               fromInner[(i + 1) * width + j] = 1;
            }
         }
         if (j < m)
         {
            const float skew = ta[i] - tb[j + 1];
            const float value = here + cost(outer[(j + 1) % m], b, a) + balance * skew * skew;
            if (value < best[i * width + j + 1])
            {
               best[i * width + j + 1] = value;
               fromInner[i * width + j + 1] = 0;
            }
         }
      }
   }
   total = best.back();
   if (!std::isfinite(total))
   {
      return {};
   }
   std::vector<Triangle> triangles;
   for (size_t i = n, j = m; i || j;)
   {
      if (fromInner[i * width + j])
      {
         --i;
         triangles.push_back({inner[i], inner[(i + 1) % n], outer[j % m]});
      }
      else
      {
         --j;
         triangles.push_back({outer[(j + 1) % m], outer[j], inner[i % n]});
      }
   }
   return triangles;
}

// Join two closed rows that run in the same direction, the outer one to the
// left of the inner one, with one triangle per edge. Dynamic programming over
// the monotone paths picks well shaped triangles while staying close to an
// even advance in arc length, so the extra edges of the denser row end in
// evenly spread triangles instead of fans. The rows are aligned at the outer
// vertices nearest to the inner row's first one. Returns nothing if every
// path folds a triangle over.
std::optional<std::vector<Triangle>>
zipper(const std::vector<V>& p, const std::vector<V>& up, const std::vector<Id>& inner, const std::vector<Id>& outer)
{
   std::vector<size_t> order(outer.size());
   for (size_t k = 0; k < order.size(); ++k)
   {
      order[k] = k;
   }
   const size_t tries = std::min<size_t>(4, order.size());
   std::ranges::partial_sort(
      order,
      order.begin() + tries,
      [&](size_t a, size_t b) { return glm::distance(p[outer[a]], p[inner[0]]) < glm::distance(p[outer[b]], p[inner[0]]); }
   );
   std::optional<std::vector<Triangle>> best;
   float lowest = INFINITY;
   for (size_t k = 0; k < tries; ++k)
   {
      float total = INFINITY;
      auto result = zipperFrom(p, up, inner, outer, order[k], total);
      if (result && total < lowest)
      {
         lowest = total;
         best = std::move(result);
      }
   }
   return best;
}

// The band between two open chains that start and end at the same vertices,
// the outer one to the left of the inner one, by the same dynamic programming
// as zipperFrom().
std::optional<std::vector<Triangle>>
zipOpen(const std::vector<V>& p, const std::vector<V>& up, const std::vector<Id>& inner, const std::vector<Id>& outer)
{
   const size_t n = inner.size() - 1, m = outer.size() - 1;
   if (n + m < 2)
   {
      return {};
   }
   auto arc = [&](const std::vector<Id>& chain)
   {
      std::vector<float> t{0};
      for (size_t i = 1; i < chain.size(); ++i)
      {
         t.push_back(t.back() + glm::distance(p[chain[i - 1]], p[chain[i]]));
      }
      for (auto& value : t)
      {
         value /= std::max(t.back(), 1e-12f);
      }
      return t;
   };
   const auto ta = arc(inner), tb = arc(outer);
   const size_t width = m + 1;
   std::vector<float> best((n + 1) * width, INFINITY);
   std::vector<char> fromInner((n + 1) * width);
   // Both first edges are rungs already; so are both last ones.
   best[1 * width + 0] = 0;
   best[0 * width + 1] = 0;
   const float balance = 4.f * float(n + m);
   for (size_t i = 0; i <= n; ++i)
   {
      for (size_t j = 0; j <= m; ++j)
      {
         const float here = best[i * width + j];
         if (!std::isfinite(here))
         {
            continue;
         }
         if (i < n && !(i + 1 == n && j == m))
         {
            const float skew = ta[i + 1] - tb[j];
            const float value = here + bandCost(p, up, inner[i], inner[i + 1], outer[j]) + balance * skew * skew;
            if (value < best[(i + 1) * width + j])
            {
               best[(i + 1) * width + j] = value;
               fromInner[(i + 1) * width + j] = 1;
            }
         }
         if (j < m && !(i == n && j + 1 == m))
         {
            const float skew = ta[i] - tb[j + 1];
            const float value = here + bandCost(p, up, outer[j + 1], outer[j], inner[i]) + balance * skew * skew;
            if (value < best[i * width + j + 1])
            {
               best[i * width + j + 1] = value;
               fromInner[i * width + j + 1] = 0;
            }
         }
      }
   }
   size_t i = n - 1, j = m;
   if (best[n * width + m - 1] < best[(n - 1) * width + m])
   {
      i = n;
      j = m - 1;
   }
   if (!std::isfinite(best[i * width + j]))
   {
      return {};
   }
   std::vector<Triangle> triangles;
   while (i + j > 1)
   {
      if (fromInner[i * width + j])
      {
         --i;
         triangles.push_back({inner[i], inner[i + 1], outer[j]});
      }
      else
      {
         --j;
         triangles.push_back({outer[j + 1], outer[j], inner[i]});
      }
   }
   return triangles;
}

// Join two closed rows like zipper(). Where the inner row already reached the
// outer one, they share vertices; the bands between those are joined one by one.
std::optional<std::vector<Triangle>>
join(const std::vector<V>& p, const std::vector<V>& up, const std::vector<Id>& inner, const std::vector<Id>& outer)
{
   std::unordered_map<Id, size_t> slot;
   for (size_t j = 0; j < outer.size(); ++j)
   {
      slot[outer[j]] = j;
   }
   std::vector<std::pair<size_t, size_t>> shared;
   for (size_t i = 0; i < inner.size(); ++i)
   {
      if (const auto it = slot.find(inner[i]); it != slot.end())
      {
         shared.emplace_back(i, it->second);
      }
   }
   if (shared.empty())
   {
      return zipper(p, up, inner, outer);
   }
   size_t turns = 0;
   for (size_t k = 0; k < shared.size(); ++k)
   {
      turns += shared[(k + 1) % shared.size()].second <= shared[k].second;
   }
   if (turns != 1)
   {
      return {};
   }
   auto chain = [](const std::vector<Id>& row, size_t from, size_t to)
   {
      std::vector<Id> result{row[from]};
      for (size_t i = (from + 1) % row.size();; i = (i + 1) % row.size())
      {
         result.push_back(row[i]);
         if (i == to)
         {
            break;
         }
      }
      return result;
   };
   std::vector<Triangle> triangles;
   for (size_t k = 0; k < shared.size(); ++k)
   {
      const auto [i0, j0] = shared[k];
      const auto [i1, j1] = shared[(k + 1) % shared.size()];
      const auto a = chain(inner, i0, i1), b = chain(outer, j0, j1);
      if (a.size() == 2 && b.size() == 2)
      {
         continue;
      }
      const auto band = zipOpen(p, up, a, b);
      if (!band)
      {
         return {};
      }
      triangles.insert(triangles.end(), band->begin(), band->end());
   }
   return triangles;
}

// Flip the longest edge of each sliver inside the patch when both new
// triangles are better shaped and keep the surface orientation. Slivers
// appear where the old boundary runs across the rows instead of along them.
void flipSlivers(const std::vector<V>& p, const std::vector<V>& up, std::vector<Triangle>& triangles)
{
   auto upright = [&](Id a, Id b, Id c)
   {
      const V normal = glm::cross(p[b] - p[a], p[c] - p[a]);
      const V reference = up[a] + up[b] + up[c];
      return glm::dot(normal, reference) > 0.25f * glm::length(normal) * glm::length(reference);
   };
   std::unordered_map<uint64_t, size_t> owner;
   for (size_t t = 0; t < triangles.size(); ++t)
   {
      for (int k = 0; k < 3; ++k)
      {
         owner[key(triangles[t][k], triangles[t][(k + 1) % 3])] = t;
      }
   }
   for (int pass = 0; pass < 3; ++pass)
   {
      bool flipped = false;
      for (size_t t = 0; t < triangles.size(); ++t)
      {
         auto tri = triangles[t];
         if (!thin(p[tri[0]], p[tri[1]], p[tri[2]]))
         {
            continue;
         }
         int longest = 0;
         for (int k = 1; k < 3; ++k)
         {
            if (glm::distance(p[tri[k]], p[tri[(k + 1) % 3]]) > glm::distance(p[tri[longest]], p[tri[(longest + 1) % 3]]))
            {
               longest = k;
            }
         }
         const Id a = tri[longest], b = tri[(longest + 1) % 3], c = tri[(longest + 2) % 3];
         const auto it = owner.find(key(b, a));
         if (it == owner.end())
         {
            continue;
         }
         const size_t u = it->second;
         Id d = none;
         for (int k = 0; k < 3; ++k)
         {
            if (triangles[u][k] != a && triangles[u][k] != b)
            {
               d = triangles[u][k];
            }
         }
         if (d == none || owner.contains(key(c, d)) || owner.contains(key(d, c)))
         {
            continue;
         }
         const Triangle first{c, a, d}, second{d, b, c};
         const float before = std::min(triangleQuality(p[a], p[b], p[c]), triangleQuality(p[b], p[a], p[d]));
         const float after = std::min(triangleQuality(p[c], p[a], p[d]), triangleQuality(p[d], p[b], p[c]));
         if (after <= before || !upright(c, a, d) || !upright(d, b, c))
         {
            continue;
         }
         for (const auto& old : {triangles[t], triangles[u]})
         {
            for (int k = 0; k < 3; ++k)
            {
               owner.erase(key(old[k], old[(k + 1) % 3]));
            }
         }
         triangles[t] = first;
         triangles[u] = second;
         for (size_t index : {t, u})
         {
            for (int k = 0; k < 3; ++k)
            {
               owner[key(triangles[index][k], triangles[index][(k + 1) % 3])] = index;
            }
         }
         flipped = true;
      }
      if (!flipped)
      {
         break;
      }
   }
}

struct Patch
{
   std::vector<V> positions;  //!< new vertices, numbered from the mesh's vertex count
   std::vector<Triangle> triangles;
};

// Rebuild the region as rows that follow the loop: a support row with one
// vertex per rim vertex, then rows that grow gradually wider and coarser
// towards the spacing of the surrounding mesh. Where a row comes close to the
// region's outer boundary it ends there: it takes over the boundary vertex,
// and the following rows run on through it. So rows fill the region up to its
// boundary instead of ending in one wide join.
std::optional<Patch>
rebuild(const Mesh& mesh, const Topology& topology, const DistanceGrid& grid, const std::vector<Id>& loop, const Region& region)
{
   constexpr int max_rows = 24;
   const auto& p = mesh.positions;
   const size_t n = loop.size();
   std::vector<V> rimNormals;
   std::vector<float> lengths;
   for (size_t i = 0; i < n; ++i)
   {
      const Id v = loop[i], next = loop[(i + 1) % n], previous = loop[(i + n - 1) % n];
      lengths.push_back(glm::distance(p[v], p[next]));
      V normal(0);
      for (Id t = topology.face(v, next), a = next; t != none;)
      {
         const auto* f = mesh.indices.data() + 3 * t;
         normal += glm::cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
         const Id b = topology.after(t, a);
         if (b == previous)
         {
            break;
         }
         a = b;
         t = topology.face(v, b);
      }
      rimNormals.push_back(glm::normalize(normal));
   }
   std::ranges::nth_element(lengths, lengths.begin() + n / 2);
   const std::vector<Id> boundary(region.outer.rbegin(), region.outer.rend());
   const size_t m = boundary.size();
   std::vector<V> outer;
   std::unordered_map<Id, size_t> slot;
   for (size_t j = 0; j < m; ++j)
   {
      outer.push_back(p[boundary[j]]);
      slot[boundary[j]] = j;
   }
   const float outerSpacing = perimeter(outer) / float(m);
   Patch patch;
   std::vector<V> all = p;
   std::vector<V> up(p.size(), V(0));
   for (Id t : region.faces)
   {
      const auto* f = mesh.indices.data() + 3 * t;
      const V normal = glm::cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
      for (int k = 0; k < 3; ++k)
      {
         up[f[k]] += normal;
      }
   }
   auto add = [&](V point, V normal)
   {
      all.push_back(point);
      up.push_back(normal);
      patch.positions.push_back(point);
      return Id(all.size() - 1);
   };
   std::vector<Id> row = loop;
   std::vector<std::pair<std::vector<Id>, size_t>> rows{{row, 0}};
   std::vector<V> normals = rimNormals;
   float width = std::min(lengths[n / 2], 1.5f * grid.cell_size);
   for (int step = 0; step < max_rows; ++step)
   {
      const size_t count = row.size();
      std::vector<V> chain;
      for (Id id : row)
      {
         chain.push_back(all[id]);
      }
      // How far each free vertex moves: a full row width, or half the room
      // left; within a row and a quarter of the boundary it ends there.
      std::vector<float> widths(count, 0.f);
      std::vector<size_t> target(count, SIZE_MAX);
      bool free = false;
      for (size_t i = 0; i < count; ++i)
      {
         if (const auto it = slot.find(row[i]); it != slot.end())
         {
            target[i] = it->second;
            continue;
         }
         free = true;
         const float room = distanceToLoop(outer, chain[i]);
         widths[i] = std::min(width, 0.5f * room);
         if (room <= 1.25f * width)
         {
            size_t nearest = 0;
            for (size_t j = 1; j < m; ++j)
            {
               if (glm::distance(outer[j], chain[i]) < glm::distance(outer[nearest], chain[i]))
               {
                  nearest = j;
               }
            }
            // Only where a boundary vertex is close by; between widely
            // spaced ones the final join spreads the row out instead.
            if (glm::distance(outer[nearest], chain[i]) <= 1.5f * width)
            {
               target[i] = nearest;
            }
         }
      }
      if (!free)
      {
         break;
      }
      for (int pass = 0; pass < 4; ++pass)
      {
         auto smoothed = widths;
         for (size_t i = 0; i < count; ++i)
         {
            if (slot.contains(row[i]))
            {
               continue;
            }
            const size_t before = (i + count - 1) % count, after = (i + 1) % count;
            const float a = slot.contains(row[before]) ? widths[i] : widths[before];
            const float b = slot.contains(row[after]) ? widths[i] : widths[after];
            smoothed[i] = std::min(widths[i], 0.25f * a + 0.5f * widths[i] + 0.25f * b);
         }
         widths = std::move(smoothed);
      }
      const auto moved = offset(grid, chain, normals, widths);
      if (!moved)
      {
         break;
      }
      // A row reaches the boundary in its own direction only: drop endings
      // that would step back along it.
      size_t start = SIZE_MAX;
      for (size_t i = 0; i < count && start == SIZE_MAX; ++i)
      {
         if (slot.contains(row[i]))
         {
            start = i;
         }
      }
      for (size_t i = 0; i < count && start == SIZE_MAX; ++i)
      {
         if (target[i] != SIZE_MAX)
         {
            start = i;
         }
      }
      auto ends = target;
      if (start != SIZE_MAX)
      {
         size_t last = target[start], travelled = 0;
         for (size_t k = 1; k <= count; ++k)
         {
            const size_t i = (start + k) % count;
            if (ends[i] == SIZE_MAX)
            {
               continue;
            }
            const size_t advance = (ends[i] + m - last) % m;
            if (2 * advance > m && !slot.contains(row[i]))
            {
               ends[i] = SIZE_MAX;
               continue;
            }
            travelled += advance;
            last = ends[i];
         }
         if (travelled > m)
         {
            for (size_t i = 0; i < count; ++i)
            {
               if (!slot.contains(row[i]))
               {
                  ends[i] = SIZE_MAX;
               }
            }
         }
      }
      // The next row: boundary vertices where it ended, new points elsewhere.
      // The support row keeps one point per rim vertex, fewer where tight
      // corners crowd them; later rows are resampled evenly between the
      // places where they end, at most halving the number of points.
      const float next = std::max(width, std::min(outerSpacing, 1.3f * width));
      std::vector<Id> built;
      auto anchored = [&](size_t i) { return ends[i] != SIZE_MAX; };
      size_t first = 0;
      while (first + 1 < count && !anchored(first))
      {
         ++first;
      }
      if (step == 0)
      {
         float travelled = INFINITY;
         for (size_t k = 0; k < count; ++k)
         {
            const size_t i = (first + k) % count;
            const size_t following = (i + 1) % count;
            if (anchored(i))
            {
               built.push_back(boundary[ends[i]]);
               travelled = 0;
            }
            else if (travelled >= 0.6f * width)
            {
               built.push_back(add((*moved)[i], rimNormals[i]));
               travelled = 0;
            }
            const V here = anchored(i) ? outer[ends[i]] : (*moved)[i];
            const V there = anchored(following) ? outer[ends[following]] : (*moved)[following];
            travelled += glm::distance(here, there);
         }
      }
      else if (std::none_of(ends.begin(), ends.end(), [](size_t e) { return e != SIZE_MAX; }))
      {
         const size_t wanted = size_t(std::lround(perimeter(*moved) / next));
         for (const auto& point : resample(grid, *moved, std::clamp(wanted, (count + 1) / 2, count)))
         {
            built.push_back(add(point, V(0)));
         }
      }
      else
      {
         for (size_t k = 0; k < count;)
         {
            const size_t i = (first + k) % count;
            built.push_back(boundary[ends[i]]);
            std::vector<V> span{outer[ends[i]]};
            size_t j = k + 1;
            for (; j < count && !anchored((first + j) % count); ++j)
            {
               span.push_back((*moved)[(first + j) % count]);
            }
            const size_t inside = span.size() - 1;
            span.push_back(outer[ends[(first + j) % count]]);
            if (inside)
            {
               const size_t wanted = size_t(std::max(0l, std::lround(perimeter(span) / next) - 1));
               for (const auto& point : resampleOpen(grid, span, std::clamp(wanted, (inside + 1) / 2, inside)))
               {
                  built.push_back(add(point, V(0)));
               }
            }
            k = j;
         }
      }
      // Two places where the row ended at the same boundary vertex merge.
      std::vector<Id> merged;
      for (Id id : built)
      {
         if (merged.empty() || merged.back() != id)
         {
            merged.push_back(id);
         }
      }
      while (merged.size() > 1 && merged.front() == merged.back())
      {
         merged.pop_back();
      }
      if (merged.size() < 3)
      {
         return {};
      }
      normals.clear();
      for (Id id : merged)
      {
         const auto s = sampleGrid(grid, all[id]);
         normals.push_back(s ? glm::normalize(s->gradient) : V(0));
         if (id >= p.size())
         {
            up[id] = normals.back();
         }
      }
      const auto band = join(all, up, row, merged);
      if (!band)
      {
         // The previous row stays the last one.
         break;
      }
      patch.triangles.insert(patch.triangles.end(), band->begin(), band->end());
      row = std::move(merged);
      rows.emplace_back(row, patch.triangles.size());
      width = next;
   }
   // Join the last row to the boundary; if that folds, end the rows one
   // earlier, down to the rim itself.
   for (;;)
   {
      const auto last = join(all, up, rows.back().first, boundary);
      if (last)
      {
         patch.triangles.resize(rows.back().second);
         patch.triangles.insert(patch.triangles.end(), last->begin(), last->end());
         break;
      }
      rows.pop_back();
      if (rows.empty())
      {
         return {};
      }
   }
   flipSlivers(all, up, patch.triangles);
   return patch;
}

struct Replacement
{
   Region region;
   Patch patch;
};

// A side bounded by another feature line close by, such as the wall of a
// shallow pocket, is a strip already: most of the fan's outer corners lie
// on a crease no farther away than the rim's own edges are long.
bool narrowWall(const Mesh& mesh, const Topology& topology, const std::vector<Id>& loop, const Region& fan)
{
   const auto& p = mesh.positions;
   if (2 * size_t(std::ranges::count_if(fan.outer, [&](Id b) { return topology.featured(b); })) <= fan.outer.size())
   {
      return false;
   }
   std::vector<float> lengths, gaps;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      lengths.push_back(glm::distance(p[loop[i]], p[loop[(i + 1) % loop.size()]]));
      float gap = INFINITY;
      for (Id b : fan.outer)
      {
         gap = std::min(gap, glm::distance(p[loop[i]], p[b]));
      }
      gaps.push_back(gap);
   }
   std::ranges::nth_element(lengths, lengths.begin() + lengths.size() / 2);
   std::ranges::nth_element(gaps, gaps.begin() + gaps.size() / 2);
   return gaps[gaps.size() / 2] < 2.f * lengths[lengths.size() / 2];
}

// True if the loop bends around the side to its left, as the rim of a pocket
// encloses its floor. Rows belong on the panel around an opening, not inside it.
bool enclosesLeft(const Mesh& mesh, const Topology& topology, const std::vector<Id>& loop)
{
   const auto& p = mesh.positions;
   const size_t n = loop.size();
   float turning = 0;
   for (size_t i = 0; i < n; ++i)
   {
      const Id v = loop[i];
      const Id t = topology.face(v, loop[(i + 1) % n]);
      const V in = p[v] - p[loop[(i + n - 1) % n]], out = p[loop[(i + 1) % n]] - p[v];
      const V normal = topology.normals[t];
      turning += std::atan2(glm::dot(glm::cross(in, out), normal), glm::dot(in, out));
   }
   return turning > 3.14159265f;
}

// Plan the rows for the side left of the loop: as wide a ring as fits cleanly,
// at least the rim's own fan.
std::optional<Replacement> plan(const Mesh& mesh, const Topology& topology, const DistanceGrid& grid, const std::vector<Id>& loop)
{
   if (enclosesLeft(mesh, topology, loop))
   {
      return {};
   }
   const auto fan = region(mesh, topology, loop, 0.f);
   if (!fan || narrowWall(mesh, topology, loop, *fan))
   {
      return {};
   }
   // As far out as the rows fit cleanly, then closer in. A neighbouring rim
   // stops the region, so a narrow gap between two rims becomes one row.
   for (float reach : {12.f, 6.f, 3.f, 0.f})
   {
      auto area = reach > 0 ? region(mesh, topology, loop, reach * grid.cell_size) : fan;
      auto patch = area ? rebuild(mesh, topology, grid, loop, *area) : std::nullopt;
      if (!patch)
      {
         continue;
      }
      // Do not trade fans for slivers: allow one more per hundred new triangles.
      auto all = mesh.positions;
      all.insert(all.end(), patch->positions.begin(), patch->positions.end());
      const auto slivers =
         std::ranges::count_if(patch->triangles, [&](const Triangle& t) { return thin(all[t[0]], all[t[1]], all[t[2]]); });
      const auto before = std::ranges::count_if(
         area->faces,
         [&](Id t)
         {
            const auto* f = mesh.indices.data() + 3 * t;
            return thin(all[f[0]], all[f[1]], all[f[2]]);
         }
      );
      if (size_t(slivers) > size_t(before) + patch->triangles.size() / 100)
      {
         continue;
      }
      return Replacement{std::move(*area), std::move(*patch)};
   }
   return {};
}

// Swap the region's triangles for the patch. Fails if the result is not closed.
bool replace(Mesh& mesh, const Replacement& replacement)
{
   Mesh trial;
   trial.positions = mesh.positions;
   trial.positions.insert(trial.positions.end(), replacement.patch.positions.begin(), replacement.patch.positions.end());
   std::vector<bool> drop(mesh.triangleCount());
   for (Id t : replacement.region.faces)
   {
      drop[t] = true;
   }
   for (size_t t = 0; t < drop.size(); ++t)
   {
      if (!drop[t])
      {
         trial.indices.insert(trial.indices.end(), mesh.indices.begin() + 3 * t, mesh.indices.begin() + 3 * t + 3);
      }
   }
   for (const auto& t : replacement.patch.triangles)
   {
      trial.indices.insert(trial.indices.end(), t.begin(), t.end());
   }
   if (!trial.isWatertight())
   {
      return false;
   }
   mesh = std::move(trial);
   return true;
}

// Drop vertices that no triangle uses any more, and their marks.
void compact(Mesh& mesh, std::vector<bool>& marks)
{
   std::vector<Id> index(mesh.positions.size(), none);
   Mesh result;
   std::vector<bool> kept;
   for (auto& i : mesh.indices)
   {
      if (index[i] == none)
      {
         index[i] = Id(result.positions.size());
         result.positions.push_back(mesh.positions[i]);
         kept.push_back(marks[i]);
      }
      result.indices.push_back(index[i]);
   }
   mesh = std::move(result);
   marks = std::move(kept);
}
}  // namespace

SupportLoopReport addSupportLoops(Mesh& mesh, const DistanceGrid& grid, const SupportLoopSettings& settings)
{
   SupportLoopReport report;
   auto loops = creaseLoops(Topology(mesh, settings.crease));
   report.loops = loops.size();
   // Long rims first: when the budget runs short, the large openings matter most.
   std::ranges::stable_sort(loops, [&](const auto& a, const auto& b) { return a.size() > b.size(); });
   report.rows.assign(mesh.positions.size(), false);
   for (auto& loop : loops)
   {
      // Each side of the loop in turn: the region left of it, then of its reverse.
      for (int side = 0; side < 2; ++side, std::ranges::reverse(loop))
      {
         const auto replacement = plan(mesh, Topology(mesh, settings.crease), grid, loop);
         const bool fits =
            replacement && mesh.triangleCount() - replacement->region.faces.size() + replacement->patch.triangles.size() <= settings.budget;
         if (fits && replace(mesh, *replacement))
         {
            ++report.strips;
            report.rows.resize(mesh.positions.size(), true);
            for (Id v : loop)
            {
               report.rows[v] = true;
            }
         }
         else
         {
            ++report.rejected;
         }
      }
   }
   if (report.strips)
   {
      compact(mesh, report.rows);
   }
   return report;
}
