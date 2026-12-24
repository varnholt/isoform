#include "core/fieldremesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include "core/crossfield.h"
#include "core/gridsurface.h"
#include "core/regularize.h"

namespace
{
using V = glm::vec3;
using Id = uint32_t;

uint64_t key(Id a, Id b)
{
   return (uint64_t(std::min(a, b)) << 32) | std::max(a, b);
}

float quality(V a, V b, V c)
{
   const auto u = b - a, v = c - b, w = a - c;
   return glm::length(glm::cross(u, v)) / (glm::dot(u, u) + glm::dot(v, v) + glm::dot(w, w));
}

// A triangle surface that changes by local edge splits, merges and turns.
struct Surface
{
   std::vector<V> p;
   std::vector<std::array<Id, 3>> faces;
   std::vector<bool> dead;
   std::vector<std::vector<uint32_t>> around;  // faces at each vertex
   std::vector<bool> locked;

   struct Edge
   {
      uint32_t s, r;  // s holds a -> b, r holds b -> a
      Id c, d;        // the corners opposite the edge in s and r
   };

   Surface(const Mesh& mesh, std::vector<bool> fixed) : p(mesh.positions), locked(std::move(fixed))
   {
      locked.resize(p.size(), false);
      around.resize(p.size());
      for (size_t t = 0; t < mesh.triangleCount(); ++t)
      {
         const auto* v = mesh.indices.data() + 3 * t;
         faces.push_back({v[0], v[1], v[2]});
         for (int k = 0; k < 3; ++k)
         {
            around[v[k]].push_back(uint32_t(t));
         }
      }
      dead.resize(faces.size(), false);
   }

   V normal(uint32_t t) const
   {
      const auto& f = faces[t];
      return glm::cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
   }

   std::vector<Id> neighbours(Id v) const
   {
      std::vector<Id> result;
      for (uint32_t t : around[v])
      {
         for (Id w : faces[t])
         {
            if (w != v && std::ranges::find(result, w) == result.end())
            {
               result.push_back(w);
            }
         }
      }
      return result;
   }

   std::optional<Edge> edge(Id a, Id b) const
   {
      Edge e{UINT32_MAX, UINT32_MAX, 0, 0};
      for (uint32_t t : around[a])
      {
         const auto& f = faces[t];
         for (int k = 0; k < 3; ++k)
         {
            if (f[k] == a && f[(k + 1) % 3] == b)
            {
               e.s = t;
               e.c = f[(k + 2) % 3];
            }
            else if (f[k] == b && f[(k + 1) % 3] == a)
            {
               e.r = t;
               e.d = f[(k + 2) % 3];
            }
         }
      }
      if (e.s == UINT32_MAX || e.r == UINT32_MAX)
      {
         return std::nullopt;
      }
      return e;
   }

   void replaceFace(uint32_t t, std::array<Id, 3> corners)
   {
      for (Id v : faces[t])
      {
         if (std::ranges::find(corners, v) == corners.end())
         {
            std::erase(around[v], t);
         }
      }
      for (Id v : corners)
      {
         if (std::ranges::find(faces[t], v) == faces[t].end())
         {
            around[v].push_back(t);
         }
      }
      faces[t] = corners;
   }

   uint32_t addFace(std::array<Id, 3> corners)
   {
      const auto t = uint32_t(faces.size());
      faces.push_back(corners);
      dead.push_back(false);
      for (Id v : corners)
      {
         around[v].push_back(t);
      }
      return t;
   }

   Id split(Id a, Id b, const Edge& e, V point)
   {
      const auto m = Id(p.size());
      p.push_back(point);
      around.emplace_back();
      locked.push_back(false);
      replaceFace(e.s, {a, m, e.c});
      addFace({m, b, e.c});
      replaceFace(e.r, {b, m, e.d});
      addFace({m, a, e.d});
      return m;
   }

   void flip(Id a, Id b, const Edge& e)
   {
      replaceFace(e.s, {e.c, e.d, b});
      replaceFace(e.r, {e.d, e.c, a});
   }

   // Merges j into i; the faces on the edge disappear.
   void collapse(Id i, Id j, const Edge& e)
   {
      for (uint32_t t : {e.s, e.r})
      {
         dead[t] = true;
         for (Id v : faces[t])
         {
            std::erase(around[v], t);
         }
      }
      for (uint32_t t : around[j])
      {
         std::ranges::replace(faces[t], j, i);
         around[i].push_back(t);
      }
      around[j].clear();
   }

   // The live faces with their vertices renumbered; `ids` maps old to new.
   Mesh compact(std::vector<Id>& ids) const
   {
      Mesh mesh;
      ids.assign(p.size(), UINT32_MAX);
      for (size_t t = 0; t < faces.size(); ++t)
      {
         if (dead[t])
         {
            continue;
         }
         for (Id v : faces[t])
         {
            if (ids[v] == UINT32_MAX)
            {
               ids[v] = Id(mesh.positions.size());
               mesh.positions.push_back(p[v]);
            }
            mesh.indices.push_back(ids[v]);
         }
      }
      return mesh;
   }
};

class FieldRemesher
{
public:
   FieldRemesher(Mesh& mesh, const DistanceGrid& grid, const std::vector<bool>& fixed, const FieldRemeshSettings& settings)
       : _surface(mesh, fixed), _grid(grid), _settings(settings), _rows(fixed)
   {
      _rows.resize(_surface.p.size(), false);
      markFeatures();
      // The vertices just outside the rows keep their place too, so the
      // triangles beside a row keep pairing with each other, not with it.
      std::vector<bool> beside(_surface.p.size(), false);
      for (Id v = 0; v < _surface.p.size(); ++v)
      {
         if (_rows[v])
         {
            for (Id w : _surface.neighbours(v))
            {
               beside[w] = true;
            }
         }
      }
      for (Id v = 0; v < _surface.p.size(); ++v)
      {
         _rows[v] = _rows[v] || beside[v];
         _surface.locked[v] = _surface.locked[v] || beside[v];
      }
   }

   // Locked and free vertices the surface has.
   std::pair<size_t, size_t> vertexCounts() const
   {
      size_t locked = 0, total = 0;
      for (Id v = 0; v < _surface.p.size(); ++v)
      {
         if (!_surface.around[v].empty())
         {
            ++total;
            locked += !free(v);
         }
      }
      return {locked, total - locked};
   }

   FieldRemeshReport run(size_t vertices)
   {
      _vertices = vertices;
      sizeField();
      refine();
      improveTriangles();
      buildField();
      for (int round = 0; round < 3; ++round)
      {
         // Pull each cluster of vertices towards its lattice point first, so
         // that merging them moves little and folds nothing.
         for (int pull = 0; pull < 4; ++pull)
         {
            snapToLattice(0.5f);
         }
         mergeLatticePoints();
         snapToLattice(1.f);
         turnAcrossLattice();
         removeSlivers();
         improveTriangles();
      }
      removeThreeFans();
      removeSlivers();
      return _report;
   }

   /// The remeshed surface, and per vertex whether it is settled: on a row, or
   /// a lattice vertex with only free neighbours.
   std::pair<Mesh, std::vector<bool>> result() const
   {
      std::vector<Id> ids;
      auto mesh = _surface.compact(ids);
      std::vector<bool> settled(mesh.positions.size(), false);
      for (Id v = 0; v < ids.size(); ++v)
      {
         if (ids[v] == UINT32_MAX)
         {
            continue;
         }
         const auto around = _surface.neighbours(v);
         settled[ids[v]] = _rows[v] || (free(v) && std::ranges::all_of(around, [&](Id w) { return free(w); }));
      }
      return {std::move(mesh), std::move(settled)};
   }

private:
   Surface _surface;
   const DistanceGrid& _grid;
   FieldRemeshSettings _settings;
   FieldRemeshReport _report;
   std::vector<float> _size;
   std::unordered_set<uint64_t> _feature;  // edges on feature lines
   CrossField _field;
   size_t _vertices = 0;     // free vertices the lattice should have
   std::vector<bool> _rows;  // the rows around openings and the vertices beside them: never change
   static constexpr float grade = 0.1f;
   static constexpr float curvedPanel = 0.995f;    // faces turning more make a vertex curved
   static constexpr float curvedShare = 0.5f;      // curved parts follow the scale only this much
   static constexpr float minimumQuality = 0.06f;  // thinner triangles are slivers

   bool offSurface(V point) const
   {
      const auto sample = sampleGrid(_grid, point);
      return !sample || std::abs(sample->value) > _settings.deviation;
   }

   bool free(Id v) const
   {
      return !_surface.locked[v];
   }

   // Feature line vertices are locked like the rows.
   void markFeatures()
   {
      auto& s = _surface;
      const float crease = std::cos(glm::radians(_settings.crease));
      std::unordered_map<uint64_t, uint32_t> first;
      for (uint32_t t = 0; t < s.faces.size(); ++t)
      {
         const auto& f = s.faces[t];
         for (int k = 0; k < 3; ++k)
         {
            const Id a = f[k], b = f[(k + 1) % 3];
            auto [it, added] = first.try_emplace(key(a, b), t);
            if (!added)
            {
               const V n = s.normal(t), m = s.normal(it->second);
               if (glm::dot(n, m) < crease * glm::length(n) * glm::length(m))
               {
                  _feature.insert(key(a, b));
                  s.locked[a] = s.locked[b] = true;
               }
            }
         }
      }
   }

   template <typename Visit>
   void forEachEdge(Visit visit) const
   {
      const auto& s = _surface;
      for (uint32_t t = 0; t < s.faces.size(); ++t)
      {
         if (s.dead[t])
         {
            continue;
         }
         const auto& f = s.faces[t];
         for (int k = 0; k < 3; ++k)
         {
            if (f[k] < f[(k + 1) % 3])
            {
               visit(f[k], f[(k + 1) % 3]);
            }
         }
      }
   }

   // Lattice spacing: the spacing of a square grid with the reduction's
   // vertex density, graded so it grows by at most `grade` per millimetre,
   // then scaled so about `_vertices` free vertices remain. Flat parts take
   // the full scale, curved parts only its square root, so broad panels stay
   // sparse while bends keep their density.
   void sizeField()
   {
      const auto& s = _surface;
      const size_t count = s.p.size();
      // The spacing of a square grid with the reduction's vertex density, and
      // whether the surface bends at the vertex.
      std::vector<float> area(count, 0.f);
      std::vector<bool> curved(count, false);
      std::vector<V> first(count, V(0));
      for (uint32_t t = 0; t < s.faces.size(); ++t)
      {
         const V n = glm::normalize(s.normal(t));
         for (Id v : s.faces[t])
         {
            area[v] += glm::length(s.normal(t)) / 6.f;
            if (glm::length(first[v]) == 0)
            {
               first[v] = n;
            }
            else if (glm::dot(first[v], n) < curvedPanel)
            {
               curved[v] = true;
            }
         }
      }
      std::vector<float> local(count, 1.f);
      for (Id v = 0; v < count; ++v)
      {
         if (area[v] > 0)
         {
            local[v] = std::sqrt(area[v]);
         }
      }
      // Spacing grows by at most `grade` per millimetre, before scaling.
      for (int pass = 0; pass < 200; ++pass)
      {
         bool changed = false;
         forEachEdge(
            [&](Id a, Id b)
            {
               const float limit = grade * glm::distance(s.p[a], s.p[b]);
               if (local[a] > local[b] + limit)
               {
                  local[a] = local[b] + limit;
                  changed = true;
               }
               else if (local[b] > local[a] + limit)
               {
                  local[b] = local[a] + limit;
                  changed = true;
               }
            }
         );
         if (!changed)
         {
            break;
         }
      }
      auto build = [&](float factor)
      {
         // Curved parts follow the scale less than flat ones: the reduction
         // already spent its vertices where the shape bends.
         for (Id v = 0; v < count; ++v)
         {
            _size[v] = local[v] * (curved[v] ? std::pow(factor, curvedShare) : factor);
         }
         // A square lattice has one point per h * h of area.
         double points = 0;
         for (uint32_t t = 0; t < s.faces.size(); ++t)
         {
            const auto& f = s.faces[t];
            float h = 0;
            int corners = 0;
            for (Id v : f)
            {
               if (free(v))
               {
                  h += _size[v];
                  ++corners;
               }
            }
            if (corners)
            {
               h /= float(corners);
               points += corners / 3. * 0.5 * glm::length(s.normal(t)) / (h * h);
            }
         }
         return points;
      };
      _size.resize(count);
      float low = 0.05f, high = 20.f;
      for (int step = 0; step < 16; ++step)
      {
         const float middle = std::sqrt(low * high);
         (build(middle) > double(_vertices) ? low : high) = middle;
      }
      build(high);
   }

   V project(V point) const
   {
      const auto projected = projectToSurface(_grid, point);
      return projected ? *projected : point;
   }

   // Split free edges until they are shorter than about half the lattice spacing.
   void refine()
   {
      auto& s = _surface;
      for (int pass = 0; pass < 8; ++pass)
      {
         struct Long
         {
            float length;
            Id a, b;
         };
         std::vector<Long> edges;
         forEachEdge(
            [&](Id a, Id b)
            {
               // Feature lines are split too, so no thin triangles stand on a
               // long feature edge; the rows stay as they are.
               const bool along = _feature.contains(key(a, b)) && !(_rows[a] && _rows[b]);
               if (!free(a) && !free(b) && !along)
               {
                  return;
               }
               const float length = glm::distance(s.p[a], s.p[b]);
               if (length > 0.35f * (_size[a] + _size[b]))
               {
                  edges.push_back({length, a, b});
               }
            }
         );
         if (edges.empty())
         {
            break;
         }
         std::ranges::sort(edges, [](const Long& x, const Long& y) { return x.length > y.length; });
         for (const auto& e : edges)
         {
            const auto faces = s.edge(e.a, e.b);
            if (!faces)
            {
               continue;
            }
            const bool along = _feature.contains(key(e.a, e.b));
            const V middle = 0.5f * (s.p[e.a] + s.p[e.b]);
            const Id m = s.split(e.a, e.b, *faces, along ? middle : project(middle));
            _size.push_back(0.5f * (_size[e.a] + _size[e.b]));
            _rows.push_back(false);
            if (along)
            {
               s.locked[m] = true;
               _feature.erase(key(e.a, e.b));
               _feature.insert(key(e.a, m));
               _feature.insert(key(m, e.b));
            }
            ++_report.splits;
         }
      }
   }

   void buildField()
   {
      const auto& s = _surface;
      const size_t count = s.p.size();
      auto& f = _field;
      f.positions = s.p;
      f.normals.assign(count, V(0));
      f.neighbours.assign(count, {});
      f.active.assign(count, false);
      f.directions.assign(count, V(0));
      f.constrained.assign(count, false);
      f.scale = _size;
      for (uint32_t t = 0; t < s.faces.size(); ++t)
      {
         if (s.dead[t])
         {
            continue;
         }
         const auto& face = s.faces[t];
         const V n = s.normal(t);
         const bool touchesFree = free(face[0]) || free(face[1]) || free(face[2]);
         for (Id v : face)
         {
            f.normals[v] += n;
            f.active[v] = f.active[v] || touchesFree;
         }
      }
      for (Id v = 0; v < count; ++v)
      {
         const float length = glm::length(f.normals[v]);
         f.normals[v] = length > 0 ? f.normals[v] / length : V(0, 0, 1);
         f.neighbours[v] = s.neighbours(v);
      }
      // Feature lines and the outer rims of the rows set the direction.
      std::vector<V> sum(count, V(0));
      forEachEdge(
         [&](Id a, Id b)
         {
            if (free(a) || free(b))
            {
               return;
            }
            bool along = _feature.contains(key(a, b));
            if (!along)
            {
               const auto e = s.edge(a, b);
               if (!e)
               {
                  return;
               }
               along = free(e->c) != free(e->d);
            }
            if (!along)
            {
               return;
            }
            const V axis = s.p[b] - s.p[a];
            for (Id v : {a, b})
            {
               V q = axis - f.normals[v] * glm::dot(f.normals[v], axis);
               if (glm::length(q) == 0)
               {
                  continue;
               }
               q = glm::normalize(q);
               if (glm::length(sum[v]) > 0)
               {
                  // Average with the earlier constraints up to quarter turns.
                  const V t = glm::cross(f.normals[v], q);
                  const V ref = sum[v];
                  V best = q;
                  for (V c : {q, -q, t, -t})
                  {
                     if (glm::dot(c, ref) > glm::dot(best, ref))
                     {
                        best = c;
                     }
                  }
                  q = best;
               }
               sum[v] += q;
               f.constrained[v] = true;
            }
         }
      );
      for (Id v = 0; v < count; ++v)
      {
         if (f.constrained[v])
         {
            f.directions[v] = glm::normalize(sum[v] - f.normals[v] * glm::dot(f.normals[v], sum[v]));
         }
      }
      f.smooth(10);
   }

   // A triangle after a change is acceptable if it turns little, is not a
   // sliver and stays on the surface.
   // `floor` lowers the sliver limit to what the triangle had before, so a
   // change may improve a sliver without fixing it completely.
   bool acceptable(V a, V b, V c, V before, float floor = minimumQuality) const
   {
      const V n = glm::cross(b - a, c - a);
      const float length = glm::length(n);
      return length > 1e-9f && glm::dot(n, before) > 0.3f * length * glm::length(before) &&
             quality(a, b, c) > std::min(floor, minimumQuality) && !offSurface((a + b + c) / 3.f);
   }

   // Faces at v stay acceptable with v at `point`, ignoring the faces in `skip`.
   bool movable(Id v, V point, Id other = UINT32_MAX, V otherPoint = V(0)) const
   {
      const auto& s = _surface;
      auto position = [&](Id w) { return w == v ? point : (w == other ? otherPoint : s.p[w]); };
      for (Id w : {v, other})
      {
         if (w == UINT32_MAX)
         {
            continue;
         }
         for (uint32_t t : s.around[w])
         {
            const auto& f = s.faces[t];
            const bool both = std::ranges::find(f, v) != f.end() && std::ranges::find(f, other) != f.end();
            if (both || (w == other && std::ranges::find(f, v) != f.end()))
            {
               continue;
            }
            // A degenerate face has no direction of its own: compare with the surface.
            const float old = quality(s.p[f[0]], s.p[f[1]], s.p[f[2]]);
            const V before = old > 0.02f || _field.normals.empty() ? s.normal(t) : _field.normals[w];
            if (!acceptable(position(f[0]), position(f[1]), position(f[2]), before, old))
            {
               return false;
            }
         }
      }
      return true;
   }

   void setPosition(Id v, V point)
   {
      _surface.p[v] = point;
      _field.positions[v] = point;
   }

   // A vertex in the middle of a nearly straight feature line, not on a row,
   // may merge into its neighbour `i` along the line: returns its other
   // neighbour on the line.
   std::optional<Id> alongFeature(Id j, Id i) const
   {
      if (_rows[j] || !_feature.contains(key(i, j)))
      {
         return std::nullopt;
      }
      std::optional<Id> other;
      for (Id w : _surface.neighbours(j))
      {
         if (w != i && _feature.contains(key(j, w)))
         {
            if (other)
            {
               return std::nullopt;
            }
            other = w;
         }
      }
      const auto& p = _surface.p;
      if (!other || glm::dot(glm::normalize(p[i] - p[j]), glm::normalize(p[*other] - p[j])) > -0.95f)
      {
         return std::nullopt;
      }
      return other;
   }

   void mergeLatticePoints()
   {
      auto& s = _surface;
      for (int pass = 0; pass < 8; ++pass)
      {
         struct Pair
         {
            float length;
            Id a, b;
         };
         std::vector<Pair> pairs;
         forEachEdge(
            [&](Id a, Id b)
            {
               const bool candidate = free(a) || free(b) || _feature.contains(key(a, b));
               if (candidate && _field.latticeStep(a, b) == std::pair{0, 0})
               {
                  pairs.push_back({glm::distance(s.p[a], s.p[b]), a, b});
               }
            }
         );
         std::ranges::sort(pairs, [](const Pair& x, const Pair& y) { return x.length < y.length; });
         size_t merged = 0;
         for (const auto& pair : pairs)
         {
            Id i = pair.a, j = pair.b;
            std::optional<Id> along;  // set when j slides along a feature line into i
            if (!free(i) && !free(j))
            {
               along = alongFeature(j, i);
               if (!along)
               {
                  std::swap(i, j);
                  along = alongFeature(j, i);
               }
               if (!along)
               {
                  continue;
               }
            }
            else if (!free(j))
            {
               std::swap(i, j);
            }
            const auto e = s.edge(i, j);
            if (!e || s.around[j].empty() || _field.latticeStep(i, j) != std::pair{0, 0})
            {
               continue;
            }
            // The two faces on the edge must be the only ones the ends share.
            const auto ni = s.neighbours(i);
            const auto nj = s.neighbours(j);
            const auto shared = std::ranges::count_if(ni, [&](Id w) { return std::ranges::find(nj, w) != nj.end(); });
            if (shared != 2)
            {
               continue;
            }
            // Prefer the lattice point, else any position that keeps the faces valid.
            std::optional<V> target;
            if (!free(i))
            {
               target = movable(j, s.p[i], i, s.p[i]) ? std::optional(s.p[i]) : std::nullopt;
            }
            else
            {
               for (V point : {project(_field.latticePoint(i)), project(0.5f * (s.p[i] + s.p[j])), s.p[i], s.p[j]})
               {
                  if (movable(j, point, i, point))
                  {
                     target = point;
                     break;
                  }
               }
            }
            if (!target)
            {
               continue;
            }
            s.collapse(i, j, *e);
            setPosition(i, *target);
            if (along)
            {
               _feature.erase(key(i, j));
               _feature.erase(key(j, *along));
               _feature.insert(key(i, *along));
            }
            ++merged;
         }
         _report.collapses += merged;
         if (!merged)
         {
            break;
         }
      }
   }

   // Where a vertex of a straight feature line may slide to: its lattice
   // point, moved onto the line between its two neighbours on the feature.
   std::optional<V> slideAlongFeature(Id v) const
   {
      if (_rows[v])
      {
         return std::nullopt;
      }
      std::vector<Id> ends;
      for (Id w : _surface.neighbours(v))
      {
         if (_feature.contains(key(v, w)))
         {
            ends.push_back(w);
         }
      }
      const auto& p = _surface.p;
      if (ends.size() != 2 || glm::dot(glm::normalize(p[ends[0]] - p[v]), glm::normalize(p[ends[1]] - p[v])) > -0.99f)
      {
         return std::nullopt;
      }
      const V a = p[ends[0]], b = p[ends[1]];
      const float t = std::clamp(glm::dot(_field.latticePoint(v) - a, b - a) / glm::dot(b - a, b - a), 0.2f, 0.8f);
      return a + t * (b - a);
   }

   void snapToLattice(float fraction)
   {
      auto& s = _surface;
      for (Id v = 0; v < s.p.size(); ++v)
      {
         if (s.around[v].empty())
         {
            continue;
         }
         std::optional<V> target;
         if (free(v))
         {
            target = project(_field.latticePoint(v));
         }
         else
         {
            target = slideAlongFeature(v);
         }
         if (!target)
         {
            continue;
         }
         for (float step : {fraction, 0.5f * fraction})
         {
            const V point = s.p[v] + step * (*target - s.p[v]);
            if (glm::distance(point, s.p[v]) > 1e-5f && movable(v, point))
            {
               setPosition(v, point);
               ++_report.snapped;
               break;
            }
         }
      }
   }

   // Turns an edge if that makes the worse of its two triangles better, on
   // nearly flat pairs off feature lines and rows: refining leaves thin
   // triangles where it may not split the rims.
   size_t improveTriangles()
   {
      auto& s = _surface;
      const float flat = std::cos(glm::radians(std::min(_settings.crease, 20.f)));
      size_t total = 0;
      for (int pass = 0; pass < 10; ++pass)
      {
         size_t turned = 0;
         std::vector<std::pair<Id, Id>> edges;
         forEachEdge([&](Id a, Id b) { edges.emplace_back(a, b); });
         for (const auto& [a, b] : edges)
         {
            if (_feature.contains(key(a, b)) || (_rows[a] && _rows[b]))
            {
               continue;
            }
            const auto e = s.edge(a, b);
            if (!e)
            {
               continue;
            }
            const auto& p = s.p;
            const float old = std::min(quality(p[a], p[b], p[e->c]), quality(p[b], p[a], p[e->d]));
            const float now = std::min(quality(p[e->c], p[e->d], p[b]), quality(p[e->d], p[e->c], p[a]));
            if (now <= 1.2f * old + 1e-4f)
            {
               continue;
            }
            const V reference = _field.normals.empty()
                                   ? glm::normalize(glm::cross(p[b] - p[a], p[e->c] - p[a]) + glm::cross(p[a] - p[b], p[e->d] - p[b]))
                                   : glm::normalize(_field.normals[a] + _field.normals[b]);
            const V left = glm::cross(p[e->d] - p[e->c], p[b] - p[e->c]), right = glm::cross(p[e->c] - p[e->d], p[a] - p[e->d]);
            if (glm::dot(left, reference) <= flat * glm::length(left) || glm::dot(right, reference) <= flat * glm::length(right))
            {
               continue;
            }
            const auto nc = s.neighbours(e->c);
            if (std::ranges::find(nc, e->d) != nc.end() || offSurface(0.5f * (p[e->c] + p[e->d])))
            {
               continue;
            }
            s.flip(a, b, *e);
            ++turned;
         }
         total += turned;
         if (!turned)
         {
            break;
         }
      }
      return total;
   }

   // A free vertex with only three triangles is a corner inside a quad once
   // paired: merge it into one of its neighbours.
   void removeThreeFans()
   {
      auto& s = _surface;
      for (Id v = 0; v < s.p.size(); ++v)
      {
         if (!free(v) || s.around[v].size() != 3)
         {
            continue;
         }
         for (Id i : s.neighbours(v))
         {
            const auto e = s.edge(i, v);
            const auto ni = s.neighbours(i);
            const auto nv = s.neighbours(v);
            if (!e || std::ranges::count_if(ni, [&](Id w) { return std::ranges::find(nv, w) != nv.end(); }) != 2 ||
                !movable(v, s.p[i], i, s.p[i]))
            {
               continue;
            }
            s.collapse(i, v, *e);
            ++_report.collapses;
            break;
         }
      }
   }

   // Merges or turns away the slivers that refining and merging left.
   void removeSlivers()
   {
      auto& s = _surface;
      for (int pass = 0; pass < 4; ++pass)
      {
         size_t fixedCount = 0;
         for (uint32_t t = 0; t < s.faces.size(); ++t)
         {
            if (s.dead[t])
            {
               continue;
            }
            const auto f = s.faces[t];
            const auto& p = s.p;
            if (!thin(p[f[0]], p[f[1]], p[f[2]]))
            {
               continue;
            }
            // Turn the longest edge if both new triangles are better.
            int longest = 0, shortest = 0;
            const auto length = [&](int i) { return glm::distance(p[f[i]], p[f[(i + 1) % 3]]); };
            for (int k = 1; k < 3; ++k)
            {
               longest = length(k) > length(longest) ? k : longest;
               shortest = length(k) < length(shortest) ? k : shortest;
            }
            if (turnIfBetter(f[longest], f[(longest + 1) % 3]))
            {
               ++fixedCount;
               continue;
            }
            // Otherwise merge the shortest edge into its locked or first end.
            // Where the lattice meets a denser feature line, the short edge
            // lies on the line: merge along its straight stretch.
            Id i = f[shortest], j = f[(shortest + 1) % 3];
            if (!free(i) && !free(j))
            {
               if (mergeAlongFeature(i, j) || mergeAlongFeature(j, i))
               {
                  ++fixedCount;
               }
               continue;
            }
            if (!free(j))
            {
               std::swap(i, j);
            }
            const auto e = s.edge(i, j);
            const auto ni = s.neighbours(i);
            const auto nj = s.neighbours(j);
            if (!e || std::ranges::count_if(ni, [&](Id w) { return std::ranges::find(nj, w) != nj.end(); }) != 2)
            {
               continue;
            }
            for (V point : {p[i], free(i) ? 0.5f * (p[i] + p[j]) : p[i]})
            {
               const V target = free(i) ? project(point) : point;
               if (movable(j, target, i, target))
               {
                  s.collapse(i, j, *e);
                  setPosition(i, target);
                  ++fixedCount;
                  break;
               }
            }
         }
         if (!fixedCount)
         {
            break;
         }
      }
   }

   // Turns the edge a-b, unless it is on a feature line or between rows, if
   // both new triangles are better than the worse of the two old ones.
   bool turnIfBetter(Id a, Id b)
   {
      auto& s = _surface;
      const auto& p = s.p;
      if (_feature.contains(key(a, b)) || (_rows[a] && _rows[b]))
      {
         return false;
      }
      const auto e = s.edge(a, b);
      const auto nc = e ? s.neighbours(e->c) : std::vector<Id>{};
      if (!e || std::ranges::find(nc, e->d) != nc.end())
      {
         return false;
      }
      const V before = _field.normals[a] + _field.normals[b];
      const float old = std::min(quality(p[a], p[b], p[e->c]), quality(p[b], p[a], p[e->d]));
      if (!acceptable(p[e->c], p[e->d], p[b], before, old) || !acceptable(p[e->d], p[e->c], p[a], before, old) ||
          std::min(quality(p[e->c], p[e->d], p[b]), quality(p[e->d], p[e->c], p[a])) <= old)
      {
         return false;
      }
      s.flip(a, b, *e);
      return true;
   }

   // Thin as the quality report counts it: the longest edge is long compared
   // with the height across it.
   static bool thin(V a, V b, V c)
   {
      const auto square = [](V d) { return glm::dot(d, d); };
      const float longest = std::max({square(b - a), square(c - b), square(a - c)});
      return quality(a, b, c) <= minimumQuality || longest > 10.f * glm::length(glm::cross(b - a, c - a));
   }

   // Merges feature line vertex `j` into its neighbour `i` along a straight
   // stretch of the line, if no face folds.
   bool mergeAlongFeature(Id i, Id j)
   {
      auto& s = _surface;
      const auto along = alongFeature(j, i);
      const auto e = along ? s.edge(i, j) : std::nullopt;
      if (!e)
      {
         return false;
      }
      const auto ni = s.neighbours(i);
      const auto nj = s.neighbours(j);
      if (std::ranges::count_if(ni, [&](Id w) { return std::ranges::find(nj, w) != nj.end(); }) != 2 || !movable(j, s.p[i], i, s.p[i]))
      {
         return false;
      }
      s.collapse(i, j, *e);
      _feature.erase(key(i, j));
      _feature.erase(key(j, *along));
      _feature.insert(key(i, *along));
      ++_report.collapses;
      return true;
   }

   static bool joinsNeighbours(std::pair<int, int> step)
   {
      return std::max(std::abs(step.first), std::abs(step.second)) == 1;
   }

   void turnAcrossLattice()
   {
      auto& s = _surface;
      std::vector<std::pair<Id, Id>> wrong;
      forEachEdge(
         [&](Id a, Id b)
         {
            if ((free(a) || free(b)) && !joinsNeighbours(_field.latticeStep(a, b)))
            {
               wrong.emplace_back(a, b);
            }
         }
      );
      for (const auto& [a, b] : wrong)
      {
         const auto e = s.edge(a, b);
         if (!e || !joinsNeighbours(_field.latticeStep(e->c, e->d)))
         {
            continue;
         }
         const auto nc = s.neighbours(e->c);
         if (std::ranges::find(nc, e->d) != nc.end())
         {
            continue;
         }
         const V before = _field.normals[a] + _field.normals[b];
         const auto& p = s.p;
         if (!acceptable(p[e->c], p[e->d], p[b], before) || !acceptable(p[e->d], p[e->c], p[a], before))
         {
            continue;
         }
         s.flip(a, b, *e);
         ++_report.flips;
      }
   }
};
}  // namespace

FieldRemeshReport remeshAlongField(
   Mesh& mesh,
   const DistanceGrid& grid,
   const std::vector<bool>& fixed,
   const FieldRemeshSettings& settings,
   std::stop_token stop
)
{
   // A closed surface has about two triangles per vertex. Aim the free
   // vertices at what the budget leaves, then correct by what came out.
   auto [locked, freeCount] = FieldRemesher(mesh, grid, fixed, settings).vertexCounts();
   const auto offset = int64_t(mesh.triangleCount()) - 2 * int64_t(locked + freeCount);
   // The budget is a ceiling: keep the triangle count the reduction chose.
   const auto budget = int64_t(settings.budget ? std::min(settings.budget, mesh.triangleCount()) : mesh.triangleCount());
   // Vertices beside feature lines and rows rarely all merge: start a little lower.
   auto target = std::max<int64_t>(16, ((budget - offset) / 2 - int64_t(locked)) * 7 / 10);
   FieldRemeshReport best;
   std::optional<Mesh> chosen;
   std::vector<bool> chosenSettled;
   std::vector<std::pair<int64_t, int64_t>> tried;  // target, triangles
   for (int attempt = 0; attempt < 3 && !stop.stop_requested(); ++attempt)
   {
      FieldRemesher remesher(mesh, grid, fixed, settings);
      const auto report = remesher.run(size_t(target));
      auto [result, settled] = remesher.result();
      const auto count = int64_t(result.triangleCount());
      if (result.isWatertight() && count <= budget && (!chosen || count > int64_t(chosen->triangleCount())))
      {
         chosen = std::move(result);
         chosenSettled = std::move(settled);
         best = report;
      }
      if (count <= budget && count * 100 >= budget * 95)
      {
         break;
      }
      // Aim between the two closest attempts, else assume each target vertex
      // costs about four triangles (merging never catches every vertex).
      tried.emplace_back(target, count);
      const int64_t goal = budget * 98 / 100;
      std::optional<std::pair<int64_t, int64_t>> below, above;
      for (const auto& t : tried)
      {
         if (t.second <= goal && (!below || t.second > below->second))
         {
            below = t;
         }
         if (t.second > goal && (!above || t.second < above->second))
         {
            above = t;
         }
      }
      if (below && above)
      {
         target = below->first + (above->first - below->first) * (goal - below->second) / (above->second - below->second);
      }
      else
      {
         target = std::max<int64_t>(16, target - (count - goal) / 4);
      }
   }
   if (!chosen || stop.stop_requested())
   {
      return {};
   }
   mesh = std::move(*chosen);
   // Turn the fans where the lattice meets the denser rows and feature lines
   // into strips; settled lattice vertices and rows stay as they are.
   regularizeSurface(mesh, grid, chosenSettled, {settings.crease, settings.deviation});
   return best;
}
