#include "core/remesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include "core/fieldremesh.h"
#include "core/gridsurface.h"
#include "core/regularize.h"
#include "core/retopology.h"
#include "core/supportloops.h"

namespace
{
using V = glm::vec3;
using Id = uint32_t;
constexpr float preferredQuality = 0.098f;
constexpr size_t maxFan = 10;
struct Vertex
{
   std::vector<Id> neighbours;
   std::vector<size_t> faces;
   bool locked = false;
   std::vector<Id> creases;
};
struct Edge
{
   Id a, b;
   float cost;
   float priority = 0;
};

V normal(V a, V b, V c)
{
   return glm::cross(b - a, c - a);
}

struct Adjacency
{
   std::vector<Vertex> vertices;
   std::vector<V> normals;
   std::vector<Edge> edges;

   Adjacency(const Mesh& m, float angle) : vertices(m.positions.size())
   {
      const float threshold = std::cos(glm::radians(angle));
      std::map<std::pair<Id, Id>, size_t> first;
      for (size_t t = 0; t < m.triangleCount(); ++t)
      {
         const auto* v = m.indices.data() + 3 * t;
         const auto& p = m.positions;
         const auto n = glm::normalize(normal(p[v[0]], p[v[1]], p[v[2]]));
         normals.push_back(n);
         for (int i = 0; i < 3; i++)
         {
            const Id a = v[i], b = v[(i + 1) % 3];
            vertices[a].faces.push_back(t);
            vertices[a].neighbours.push_back(b);
            auto [it, added] = first.emplace(std::minmax(a, b), t);
            if (!added)
            {
               if (glm::dot(n, normals[it->second]) < threshold)
               {
                  vertices[a].locked = vertices[b].locked = true;
                  vertices[a].creases.push_back(b);
                  vertices[b].creases.push_back(a);
               }
               edges.push_back({a, b, 0});
            }
         }
      }
   }
};

// For closed surfaces the two common neighbours must be exactly the opposite
// corners of the incident faces. Also exclude the tetrahedron (shared link edge).
bool linkValid(const Mesh& m, const Adjacency& adj, Id a, Id b)
{
   const auto& ring = adj.vertices[b].neighbours;
   int common = 0;
   for (Id v : adj.vertices[a].neighbours)
   {
      if (std::find(ring.begin(), ring.end(), v) != ring.end())
      {
         ++common;
      }
   }
   if (common != 2)
   {
      return false;
   }
   for (size_t t : adj.vertices[a].faces)
   {
      const auto* v = m.indices.data() + 3 * t;
      if (std::find(v, v + 3, b) != v + 3)
      {
         continue;
      }
      for (size_t u : adj.vertices[b].faces)
      {
         const auto* w = m.indices.data() + 3 * u;
         if (std::all_of(v, v + 3, [&](Id x) { return x == a || std::find(w, w + 3, x) != w + 3; }))
         {
            return false;
         }
      }
   }
   return true;
}

bool safeMove(const Mesh& m, const Adjacency& adj, Id a, Id b, V point)
{
   for (size_t t : adj.vertices[a].faces)
   {
      const auto* v = m.indices.data() + 3 * t;
      if (a != b && std::find(v, v + 3, b) != v + 3)
      {
         continue;
      }
      const auto pos = [&](Id x) { return x == a ? point : m.positions[x]; };
      const V n = normal(pos(v[0]), pos(v[1]), pos(v[2]));
      if (!(glm::dot(n, adj.normals[t]) > 0.5f * glm::length(n)))
      {
         return false;
      }
   }
   return true;
}

// Keep the survivor fixed. Removing an interior coplanar vertex or a
// collinear crease sample this way leaves even a very large plane unchanged.
float planeError(const Mesh& mesh, const Adjacency& adj, Id from, Id to, float epsilon)
{
   const auto& v = adj.vertices[from];
   const auto& p = mesh.positions;
   const auto delta = p[to] - p[from];
   if (v.locked)
   {
      if (v.creases.size() != 2 || (v.creases[0] != to && v.creases[1] != to))
      {
         return INFINITY;
      }
      const auto other = p[v.creases[0] == to ? v.creases[1] : v.creases[0]] - p[from];
      if (glm::dot(delta, other) >= 0 || glm::length(glm::cross(delta, other)) > epsilon * glm::length(delta - other))
      {
         return INFINITY;
      }
   }
   float worst = 0;
   for (auto t : v.faces)
   {
      worst = std::max(worst, std::abs(glm::dot(adj.normals[t], delta)));
   }
   return worst;
}

// Returns how far a straight span strays from the sampled surface, checked at every cell along it.
float spanError(const DistanceGrid& g, V a, V b)
{
   float worst = 0;
   const int steps = std::max(2, static_cast<int>(std::ceil(glm::distance(a, b) / g.cell_size)));
   for (int i = 1; i < steps; i++)
   {
      const auto s = sampleGrid(g, glm::mix(a, b, float(i) / steps));
      worst = std::max(worst, s ? std::abs(s->value) : INFINITY);
   }
   return worst;
}

// Check new spans against the sampled surface, including interior points
// along long edges. The local tangent planes alone can miss a nearby recess.
bool followsSurface(const Mesh& mesh, const Adjacency& adj, const DistanceGrid& g, Id from, Id to, float tolerance)
{
   for (auto id : adj.vertices[from].neighbours)
   {
      if (id != to && spanError(g, mesh.positions[to], mesh.positions[id]) > tolerance)
      {
         return false;
      }
   }
   return true;
}

// A zero plane error alone allows a whole planar patch to collapse into
// a single fan. Check surviving triangles in the one-ring before accepting
// a move. A right isosceles triangle scores 0.25, a sliver approaches zero.
float triangleQuality(V a, V b, V c)
{
   const auto u = b - a, v = c - b, w = a - c;
   return glm::length(glm::cross(u, v)) / (glm::dot(u, u) + glm::dot(v, v) + glm::dot(w, w));
}

bool balancedStar(const Mesh& mesh, const Adjacency& adj, Id from, Id to, float minimum)
{
   const auto& p = mesh.positions;
   const auto& a = adj.vertices[from];
   const auto& b = adj.vertices[to];
   // The endpoints lose one another and share two opposite vertices.
   if (a.neighbours.size() + b.neighbours.size() > maxFan + 4)
   {
      return false;
   }
   for (auto t : a.faces)
   {
      auto* f = mesh.indices.data() + 3 * t;
      if (std::find(f, f + 3, to) != f + 3)
      {
         continue;
      }
      auto pos = [&](Id i) { return p[i == from ? to : i]; };
      const float after = triangleQuality(pos(f[0]), pos(f[1]), pos(f[2]));
      if (after < minimum && after < triangleQuality(p[f[0]], p[f[1]], p[f[2]]))
      {
         return false;
      }
   }
   return true;
}

// Keep existing endpoints on the source surface. Removing a corner costs
// more than removing a sample along a crease, even on a short edge.
float budgetCost(const Mesh& mesh, const Adjacency& adj, Id from, Id to)
{
   const auto& v = adj.vertices[from];
   const auto delta = mesh.positions[to] - mesh.positions[from];
   const float length2 = glm::dot(delta, delta);
   float cost = 0.01f * length2;
   for (auto t : v.faces)
   {
      const float d = glm::dot(delta, adj.normals[t]);
      cost += d * d;
   }
   if (v.locked)
   {
      if (v.creases.size() != 2 || (v.creases[0] != to && v.creases[1] != to))
      {
         return cost + 16.f * length2;
      }
      const auto other = mesh.positions[v.creases[0] == to ? v.creases[1] : v.creases[0]] - mesh.positions[from];
      const auto cross = glm::cross(delta, other);
      cost += 4.f * glm::dot(cross, cross) / std::max(1e-12f, glm::dot(other, other));
   }
   return cost;
}

// Moves every vertex onto its parent (itself if it stays), drops the
// triangles that collapse and the unused vertices.
void mergeVertices(Mesh& m, const std::vector<Id>& parent)
{
   Mesh result;
   std::vector<Id> index(m.positions.size());
   for (Id i = 0; i < m.positions.size(); ++i)
   {
      if (parent[i] == i)
      {
         index[i] = static_cast<Id>(result.positions.size());
         result.positions.push_back(m.positions[i]);
      }
   }
   for (size_t t = 0; t < m.indices.size(); t += 3)
   {
      const Id a = parent[m.indices[t]], b = parent[m.indices[t + 1]], c = parent[m.indices[t + 2]];
      if (a != b && b != c && a != c)
      {
         result.indices.insert(result.indices.end(), {index[a], index[b], index[c]});
      }
   }
   m = std::move(result);
}

size_t collapse(Mesh& m, const DistanceGrid& g, RemeshSettings settings, float minimum, bool budgetOnly = false)
{
   Adjacency adj(m, settings.feature_angle);
   auto& p = m.positions;
   const bool adaptive = settings.deviation > 0;
   const float flat = std::min(settings.deviation, 0.0001f * g.cell_size);
   // Plane error protects curved patches. A length penalty breaks ties on flats.
   for (auto& e : adj.edges)
   {
      const auto delta = p[e.b] - p[e.a];
      if (budgetOnly)
      {
         const float ab = budgetCost(m, adj, e.a, e.b), ba = budgetCost(m, adj, e.b, e.a);
         if (ab < ba)
         {
            std::swap(e.a, e.b);
         }
         e.cost = std::min(ab, ba);
         continue;
      }
      if (adaptive)
      {
         const auto ab = planeError(m, adj, e.a, e.b, flat);
         const auto ba = planeError(m, adj, e.b, e.a, flat);
         if (ab < ba)
         {
            std::swap(e.a, e.b);
         }
         e.cost = std::min(ab, ba);
         if (settings.optimize_diagonals)
         {
            // Coarsen short edges before longer spans, even across a
            // planar/curved transition. Prefer the less crowded survivor.
            const float length = glm::length(delta) / g.cell_size;
            e.priority = length + 2.f * e.cost / settings.deviation;
            if (ab == ba && adj.vertices[e.a].neighbours.size() > adj.vertices[e.b].neighbours.size())
            {
               std::swap(e.a, e.b);
            }
         }
         continue;
      }
      e.cost = 0.05f * glm::dot(delta, delta);
      for (Id id : {e.a, e.b})
      {
         for (auto t : adj.vertices[id].faces)
         {
            const float d = glm::dot(adj.normals[t], delta) * 0.5f;
            e.cost += d * d;
         }
      }
   }
   std::stable_sort(
      adj.edges.begin(),
      adj.edges.end(),
      [&](auto a, auto b)
      {
         if (adaptive && settings.optimize_diagonals)
         {
            return a.priority < b.priority;
         }
         if (adaptive && a.cost <= flat && b.cost <= flat)
         {
            return glm::distance(p[a.a], p[a.b]) < glm::distance(p[b.a], p[b.b]);
         }
         return a.cost < b.cost;
      }
   );
   std::vector<Id> parent(p.size());
   for (Id i = 0; i < p.size(); ++i)
   {
      parent[i] = i;
   }
   std::vector<bool> blocked(p.size());
   size_t count = 0;
   for (const auto& edge : adj.edges)
   {
      Id a = edge.a, b = edge.b;
      const float cost = edge.cost;
      const bool enough = m.triangleCount() - 2 * count <= settings.target_triangles;
      if (adaptive && settings.optimize_diagonals)
      {
         if (cost > settings.deviation || (enough && (cost > flat || minimum < preferredQuality)))
         {
            continue;
         }
      }
      else if (adaptive ? cost > (enough ? flat : settings.deviation) : enough)
      {
         break;
      }
      if (blocked[a] || blocked[b])
      {
         continue;
      }
      if (budgetOnly)
      {
         if (!linkValid(m, adj, a, b))
         {
            continue;
         }
         auto valid = [&](Id from, Id to)
         { return safeMove(m, adj, from, to, p[to]) && (minimum == 0 || balancedStar(m, adj, from, to, minimum)); };
         if (!valid(b, a))
         {
            if (!valid(a, b) || budgetCost(m, adj, a, b) > cost * 2.f)
            {
               continue;
            }
            std::swap(a, b);
         }
      }
      else if (adaptive)
      {
         if (!linkValid(m, adj, a, b))
         {
            continue;
         }
         auto valid = [&](Id from, Id to)
         {
            return (!settings.optimize_diagonals || balancedStar(m, adj, from, to, minimum)) && safeMove(m, adj, from, to, p[to]) &&
                   (cost <= flat || followsSurface(m, adj, g, from, to, settings.deviation));
         };
         if (!valid(b, a))
         {
            if (planeError(m, adj, a, b, flat) > cost || !valid(a, b))
            {
               continue;
            }
            std::swap(a, b);
         }
      }
      else
      {
         if (adj.vertices[a].locked || adj.vertices[b].locked || glm::distance(p[a], p[b]) > 2 * g.cell_size || !linkValid(m, adj, a, b))
         {
            continue;
         }
         const auto q = projectToSurface(g, (p[a] + p[b]) * 0.5f);
         if (!q || !safeMove(m, adj, a, b, *q) || !safeMove(m, adj, b, a, *q))
         {
            continue;
         }
         p[a] = *q;
      }
      parent[b] = a;
      // Disjoint face stars keep the remaining checks valid until the next pass.
      for (Id id : {a, b})
      {
         for (auto v : adj.vertices[id].neighbours)
         {
            blocked[v] = true;
         }
      }
      ++count;
   }
   if (count)
   {
      mergeVertices(m, parent);
   }
   return count;
}

// Rotate diagonals on almost planar pairs to suppress long triangle fans.
// Each batch uses disjoint triangles. Existing and newly inserted edges
// cannot be reused as diagonals, preserving the surface connectivity.
size_t improveDiagonals(Mesh& m, float angle, float tolerance)
{
   struct Side
   {
      Id a, b, c;
      size_t t;
   };
   std::map<std::pair<Id, Id>, Side> first;
   std::vector<std::pair<Side, Side>> pairs;
   std::vector<size_t> degree(m.positions.size());
   for (size_t t = 0; t < m.triangleCount(); t++)
   {
      const auto* v = m.indices.data() + 3 * t;
      for (int i = 0; i < 3; i++)
      {
         ++degree[v[i]];
         Side side{v[i], v[(i + 1) % 3], v[(i + 2) % 3], t};
         auto [it, added] = first.emplace(std::minmax(side.a, side.b), side);
         if (!added)
         {
            pairs.emplace_back(it->second, side);
         }
      }
   }
   const auto threshold = std::cos(glm::radians(std::min(angle, 8.f)));
   const auto& p = m.positions;
   size_t flips = 0;
   std::vector<bool> used(m.triangleCount());
   for (auto [s, r] : pairs)
   {
      if (used[s.t] || used[r.t])
      {
         continue;
      }
      auto a = p[s.a], b = p[s.b], c = p[s.c], d = p[r.c];
      const float before = std::min(triangleQuality(a, b, c), triangleQuality(b, a, d));
      const float after = std::min(triangleQuality(c, d, b), triangleQuality(d, c, a));
      if (degree[s.c] >= maxFan || degree[r.c] >= maxFan || after <= before * 1.01f)
      {
         continue;
      }
      const auto n = glm::normalize(normal(a, b, c));
      if (glm::dot(n, glm::normalize(normal(b, a, d))) < threshold || std::abs(glm::dot(d - a, n)) > tolerance ||
          glm::dot(n, normal(c, d, b)) <= 0 || glm::dot(n, normal(d, c, a)) <= 0)
      {
         continue;
      }
      if (!first.emplace(std::minmax(s.c, r.c), s).second)
      {
         continue;
      }
      const std::array<Id, 3> left{s.c, r.c, s.b}, right{r.c, s.c, s.a};
      std::copy(left.begin(), left.end(), m.indices.begin() + 3 * s.t);
      std::copy(right.begin(), right.end(), m.indices.begin() + 3 * r.t);
      --degree[s.a];
      --degree[s.b];
      ++degree[s.c];
      ++degree[r.c];
      used[s.t] = used[r.t] = true;
      ++flips;
   }
   return flips;
}

// Compare areas in log space so a 2:1 change costs the same at any
// scale. Recompute the incident triangles after each accepted vertex move.
struct Spacing
{
   float energy = 0;
   float worst = 1;
};

Spacing spacing(const Mesh& mesh, const Vertex& vertex, Id id, V point)
{
   Spacing result;
   float mean = 0;
   int count = 0;
   for (auto t : vertex.faces)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      auto pos = [&](Id i) { return i == id ? point : mesh.positions[i]; };
      const auto a = pos(v[0]), b = pos(v[1]), c = pos(v[2]);
      const float area = glm::length(normal(a, b, c));
      if (!(area > 0))
      {
         return {INFINITY, 0};
      }
      const float logArea = std::log(area);
      const float delta = logArea - mean;
      mean += delta / float(++count);
      const float quality = triangleQuality(a, b, c);
      result.energy += delta * (logArea - mean) + 2.f * (1.f - std::sqrt(12.f) * quality);
      result.worst = std::min(result.worst, quality);
   }
   return result;
}

// Match only mutual continuations on the polygon boundary. A diagonal
// hidden by pairing must never compete with the visible edge of a strip.
struct Span
{
   Id a, middle, b;
};

struct AreaPair
{
   // The paired mesh owns these faces throughout relaxation.
   const PolygonFace* first;
   const PolygonFace* second;
};

struct RowConstraints
{
   std::vector<Span> spans;
   std::vector<AreaPair> pairs;
   std::vector<std::array<Id, 4>> quads;
};

std::vector<RowConstraints> traceRows(const PolygonMesh& mesh, float crease)
{
   const auto& p = mesh.positions;
   std::vector<std::vector<Id>> ring(p.size());
   std::vector<RowConstraints> rows(p.size());
   // Register a shared edge once with every vertex that can change
   // either polygon's area. Never compare across a deliberate crease.
   std::map<std::pair<Id, Id>, const PolygonFace*> sides;
   const float threshold = std::cos(glm::radians(crease));
   auto faceNormal = [&](const PolygonFace& face)
   {
      const auto& v = face.corners;
      return glm::normalize(glm::cross(p[v[2]] - p[v[0]], p[v[3]] - p[v[1]]));
   };
   for (const auto& face : mesh.faces)
   {
      const auto& v = face.corners;
      const int count = face.quad() ? 4 : 3;
      for (int j = 0; j < count; ++j)
      {
         auto [it, added] = sides.emplace(std::minmax(v[j], v[(j + 1) % count]), &face);
         if (!added && glm::dot(faceNormal(face), faceNormal(*it->second)) > threshold)
         {
            const AreaPair pair{&face, it->second};
            for (int k = 0; k < count; ++k)
            {
               rows[v[k]].pairs.push_back(pair);
            }
            const auto& other = *it->second;
            for (int k = 0; k < (other.quad() ? 4 : 3); ++k)
            {
               auto x = other.corners[k];
               if (x != v[j] && x != v[(j + 1) % count])
               {
                  rows[x].pairs.push_back(pair);
               }
            }
         }
         // The surface is closed, so each outgoing half-edge occurs once.
         ring[v[j]].push_back(v[(j + 1) % count]);
         if (face.quad())
         {
            rows[v[j]].quads.push_back(v);
         }
      }
   }
   for (Id i = 0; i < p.size(); ++i)
   {
      // Avoid quadratic work at exceptional high-valence poles.
      if (ring[i].size() > maxFan)
      {
         continue;
      }
      const auto opposite = [&](Id a)
      {
         const auto axis = glm::normalize(p[a] - p[i]);
         // Allow about 35 degrees of curvature between successive edges.
         float best = -0.82f;
         Id result = i;
         for (auto b : ring[i])
         {
            const float dot = glm::dot(axis, glm::normalize(p[b] - p[i]));
            if (dot < best)
            {
               best = dot;
               result = b;
            }
         }
         return result;
      };
      for (auto a : ring[i])
      {
         const auto b = opposite(a);
         if (b != i && a < b && opposite(b) == a)
         {
            // Moving either end can undo the straightening at the centre.
            for (auto j : {a, i, b})
            {
               rows[j].spans.push_back({a, i, b});
            }
         }
      }
   }
   return rows;
}

float rowEnergy(const Mesh& mesh, const RowConstraints& row, Id id, V point)
{
   const auto pos = [&](Id i) { return i == id ? point : mesh.positions[i]; };
   float energy = 0;
   auto area = [&](const PolygonFace& face)
   {
      const auto& v = face.corners;
      auto a = pos(v[0]), c = pos(v[2]);
      float result = glm::length(normal(a, pos(v[1]), c));
      if (face.quad())
      {
         result += glm::length(normal(a, c, pos(v[3])));
      }
      return result;
   };
   for (const auto& pair : row.pairs)
   {
      const float a = area(*pair.first), b = area(*pair.second);
      // Ignore gradual transitions. Saturate the penalty at a large
      // mismatch so broad planes do not pull small detail off its rim.
      if (!(a > 0 && b > 0))
      {
         return INFINITY;
      }
      const float excess = std::max(0.f, 1.f - 4.f * std::min(a, b) / std::max(a, b));
      energy += 100.f * excess * excess;
   }
   for (auto [a, middle, b] : row.spans)
   {
      const auto u = pos(a) - pos(middle), v = pos(b) - pos(middle);
      const float la = glm::length(u), lb = glm::length(v);
      if (!(la > 0 && lb > 0))
      {
         return INFINITY;
      }
      const float ratio = (la - lb) / (la + lb);
      const float imbalance = ratio * ratio;
      // The normalized midpoint error contains both bending and length
      // imbalance. Subtract the collinear part to weight them separately.
      const auto offset = (u + v) / (la + lb);
      const float bend = glm::dot(offset, offset) - imbalance;
      // Prefer low bend while allowing gradual changes of scale. The quadratic
      // term in imbalance discourages abrupt jumps on otherwise straight rows.
      energy += 350.f * bend + 10.f * imbalance + 150.f * imbalance * imbalance;
   }
   for (const auto& q : row.quads)
   {
      std::array<V, 4> edges;
      for (int j = 0; j < 4; ++j)
      {
         const auto edge = pos(q[(j + 1) % 4]) - pos(q[j]);
         const auto length = glm::length(edge);
         if (!(length > 0))
         {
            return INFINITY;
         }
         edges[j] = edge / length;
      }
      // A fourth power mainly penalizes the most skewed corners.
      for (int j = 0; j < 4; ++j)
      {
         const float cosine = glm::dot(edges[j], edges[(j + 1) % 4]);
         energy += 80.f * cosine * cosine * cosine * cosine;
      }
   }
   return energy;
}

size_t balanceSpacing(
   Mesh& mesh,
   const DistanceGrid& grid,
   const RemeshSettings& settings,
   const std::vector<V>& original,
   const Adjacency& adj,
   const FlowConstraints& flow,
   const std::vector<RowConstraints>& rows
)
{
   const float limit = 1.5f * grid.cell_size;
   size_t moved = 0;
   for (Id i = 0; i < mesh.positions.size(); ++i)
   {
      const auto& vertex = adj.vertices[i];
      if (vertex.neighbours.empty())
      {
         continue;
      }
      auto& p = mesh.positions[i];
      if (vertex.locked)
      {
         // Slide along an unbranched, nearly straight crease. Leave
         // corners, junctions and the end points of a feature fixed.
         if (vertex.creases.size() != 2)
         {
            continue;
         }
         const auto a = mesh.positions[vertex.creases[0]], b = mesh.positions[vertex.creases[1]];
         const auto u = a - p, v = b - p;
         if (glm::dot(u, v) >= -0.995f * glm::length(u) * glm::length(v))
         {
            continue;
         }
         const auto axis = glm::normalize(b - a);
         const float step = glm::dot((u + v) * 0.5f, axis);
         if (std::abs(step) < 0.0001f * grid.cell_size)
         {
            continue;
         }
         const auto before = spacing(mesh, vertex, i, p);
         for (float scale : {0.7f, 0.35f, 0.175f})
         {
            const auto q = p + axis * std::clamp(scale * step, -limit, limit);
            const auto shift = q - original[i];
            if (glm::length(shift) > limit || !safeMove(mesh, adj, i, i, q))
            {
               continue;
            }
            if (std::ranges::any_of(
                   vertex.faces,
                   [&](size_t t)
                   { return std::abs(glm::dot(shift, adj.normals[t])) > std::min(settings.deviation, 0.05f * grid.cell_size); }
                ))
            {
               continue;
            }
            const auto after = spacing(mesh, vertex, i, q);
            if (after.worst >= std::min(0.12f, before.worst) && after.energy < before.energy)
            {
               p = q;
               ++moved;
               break;
            }
         }
         continue;
      }
      const auto surface = sampleGrid(grid, p);
      if (!surface || glm::length(surface->gradient) < 0.25f)
      {
         continue;
      }
      const auto n = glm::normalize(surface->gradient);
      // Try both the neighbour average and the patch centroid. The latter
      // pulls the shared vertex towards larger triangles.
      V uniform(0), weighted(0);
      float total = 0;
      for (auto t : vertex.faces)
      {
         const auto* v = mesh.indices.data() + 3 * t;
         const auto a = mesh.positions[v[0]] - p, b = mesh.positions[v[1]] - p, c = mesh.positions[v[2]] - p;
         const float area = glm::length(normal(a, b, c));
         weighted += area * (a + b + c);
         total += area;
      }
      if (!(total > 0))
      {
         continue;
      }
      weighted /= 3.f * total;
      for (auto j : vertex.neighbours)
      {
         uniform += mesh.positions[j] - p;
      }
      uniform /= float(vertex.neighbours.size());
      // Near junctions, opposing edges on the two sides of a cut can
      // belong to different runs. Give the field fit more weight and limit displacement there.
      const bool freeStrip =
         !rows.empty() &&
         std::count_if(vertex.neighbours.begin(), vertex.neighbours.end(), [&](Id j) { return adj.vertices[j].locked; }) < 2;
      V correction(0);
      float count = 0;
      auto energy = [&](V point)
      {
         auto value = spacing(mesh, vertex, i, point);
         if (!flow.empty())
         {
            for (const auto& link : flow[i])
            {
               const auto edge = mesh.positions[link.neighbour] - point;
               const float error = glm::dot(edge, link.across);
               value.energy += 10.f * error * error / std::max(glm::dot(edge, edge), 1.e-12f);
            }
         }
         if (!rows.empty())
         {
            value.energy += (freeStrip ? 1.f : 0.2f) * rowEnergy(mesh, rows[i], i, point);
         }
         return value;
      };
      if (!flow.empty())
      {
         for (const auto& link : flow[i])
         {
            correction += link.across * glm::dot(mesh.positions[link.neighbour] - p, link.across);
            ++count;
         }
         correction *= 2.f / std::max(count, 2.f);
      }
      auto best = energy(p);
      V midpoint(0), descent(0);
      if (!rows.empty() && !rows[i].spans.empty())
      {
         for (auto [a, middle, b] : rows[i].spans)
         {
            if (middle == i)
            {
               midpoint += 0.5f * ((mesh.positions[a] - p) + (mesh.positions[b] - p));
            }
         }
         // Estimate a downhill step per coordinate. Project and validate it
         // exactly as for the centroid proposals below.
         const float h = 0.01f * grid.cell_size;
         for (int k = 0; k < 3; ++k)
         {
            V step(0);
            step[k] = h;
            const float plus = energy(p + step).energy, minus = energy(p - step).energy;
            const float floor = 0.00001f * std::max(1.f, best.energy);
            descent[k] = 0.5f * h * (minus - plus) / std::max(floor, plus + minus - 2 * best.energy);
         }
         if (!std::isfinite(glm::length(descent)))
         {
            descent = V(0);
         }
      }
      V candidate = p;
      for (auto delta : {uniform, weighted, correction, midpoint, descent})
      {
         delta -= n * glm::dot(delta, n);
         const float length = glm::length(delta);
         if (length < 0.0001f * grid.cell_size)
         {
            continue;
         }
         // Permit longer slides only on smooth strips. Test the path
         // through the distance grid as well as the incident face planes.
         const float travel = freeStrip ? 2.f * limit : limit;
         delta *= std::min(0.8f, travel / length);
         for (float scale : {1.f, 0.5f, 0.25f, 0.125f})
         {
            const auto q = projectToSurface(grid, p + scale * delta);
            if (!q || glm::distance(*q, original[i]) > travel || !safeMove(mesh, adj, i, i, *q))
            {
               continue;
            }
            const auto shift = *q - original[i];
            // Bound displacement against each original face plane across
            // all passes, while allowing longer motion along a flat strip.
            if (std::ranges::any_of(vertex.faces, [&](size_t t) { return std::abs(glm::dot(shift, adj.normals[t])) > settings.deviation; }))
            {
               continue;
            }
            const auto mid = sampleGrid(grid, original[i] + 0.5f * shift);
            if (!mid || std::abs(mid->value) > settings.deviation)
            {
               continue;
            }
            if (glm::length(shift) > limit)
            {
               const auto early = sampleGrid(grid, original[i] + 0.25f * shift);
               const auto late = sampleGrid(grid, original[i] + 0.75f * shift);
               if (!early || !late || std::abs(early->value) > settings.deviation || std::abs(late->value) > settings.deviation)
               {
                  continue;
               }
            }
            auto trial = energy(*q);
            if (trial.energy < best.energy && trial.worst >= std::min(0.12f, best.worst))
            {
               best = trial;
               candidate = *q;
            }
         }
      }
      if (candidate != p)
      {
         p = candidate;
         ++moved;
      }
   }
   return moved;
}

// Thin as the quality report counts it: the longest edge is more than ten
// times the height across it.
bool thinTriangle(V a, V b, V c)
{
   const auto square = [](V d) { return glm::dot(d, d); };
   const float longest = std::max({square(b - a), square(c - b), square(a - c)});
   return longest > 10.f * glm::length(normal(a, b, c));
}

// One pass over the thin triangles of a mesh: each either turns its longest
// edge, where the two triangles on it are nearly flat, or merges its shortest
// edge, where that moves the surface less than the deviation. A change is
// kept only if it folds nothing, leaves fewer thin triangles and no edge
// strays farther from the surface than the deviation or than it did before.
// Changes in one pass touch disjoint neighbourhoods, so the adjacency stays
// valid.
class ThinTrianglePass
{
public:
   ThinTrianglePass(Mesh& mesh, const DistanceGrid& grid, float angle, float deviation)
       : _m(mesh),
         _g(grid),
         _adj(mesh, angle),
         _flat(std::cos(glm::radians(std::min(angle, 20.f)))),
         _deviation(deviation),
         _parent(mesh.positions.size()),
         _blocked(mesh.positions.size())
   {
      for (Id i = 0; i < _parent.size(); ++i)
      {
         _parent[i] = i;
      }
      for (size_t t = 0; t < _m.triangleCount(); ++t)
      {
         for (int k = 0; k < 3; ++k)
         {
            _across[{corner(t, k), corner(t, (k + 1) % 3)}] = t;
         }
      }
   }

   // Returns the number of changes.
   size_t run()
   {
      size_t changes = 0;
      for (size_t t = 0; t < _m.triangleCount(); ++t)
      {
         if (thin(t) && std::ranges::none_of(std::array{0, 1, 2}, [&](int k) { return _blocked[corner(t, k)]; }) &&
             (turnLongestEdge(t) || mergeShortestEdge(t)))
         {
            ++changes;
         }
      }
      if (changes)
      {
         mergeVertices(_m, _parent);
      }
      return changes;
   }

private:
   Mesh& _m;
   const DistanceGrid& _g;
   const Adjacency _adj;
   const float _flat;  // the two triangles on a turned edge differ less than this (cosine)
   const float _deviation;
   std::vector<Id> _parent;
   std::vector<bool> _blocked;                   // vertices whose neighbourhood changed in this pass
   std::map<std::pair<Id, Id>, size_t> _across;  // the triangle on each directed edge

   Id corner(size_t t, int k) const
   {
      return _m.indices[3 * t + k];
   }

   V at(Id v) const
   {
      return _m.positions[v];
   }

   bool thin(size_t t) const
   {
      return thinTriangle(at(corner(t, 0)), at(corner(t, 1)), at(corner(t, 2)));
   }

   // The edge of t that is longest (or shortest), as its first corner.
   int edgeBy(size_t t, bool longest) const
   {
      const auto length = [&](int k) { return glm::distance(at(corner(t, k)), at(corner(t, (k + 1) % 3))); };
      int best = 0;
      for (int k = 1; k < 3; ++k)
      {
         best = ((length(k) > length(best)) == longest) ? k : best;
      }
      return best;
   }

   void block(Id a, Id b)
   {
      for (Id id : {a, b})
      {
         _blocked[id] = true;
         for (Id v : _adj.vertices[id].neighbours)
         {
            _blocked[v] = true;
         }
      }
   }

   // Turns the longest edge a-b of t into c-d if both new triangles are better,
   // not thin, and nearly flat with the old ones, and c-d follows the surface
   // as well as a-b did.
   bool turnLongestEdge(size_t t)
   {
      const int k = edgeBy(t, true);
      const Id a = corner(t, k), b = corner(t, (k + 1) % 3), c = corner(t, (k + 2) % 3);
      const auto other = _across.find({b, a});
      if (other == _across.end())
      {
         return false;
      }
      const size_t u = other->second;
      Id d = corner(u, 0);
      for (int i = 0; i < 3; ++i)
      {
         d = (corner(u, i) != a && corner(u, i) != b) ? corner(u, i) : d;
      }
      const auto& ring = _adj.vertices[c].neighbours;
      const V n = _adj.normals[t];
      const auto keeps = [&](V p, V q, V r)
      {
         const V m = normal(p, q, r);
         return glm::dot(m, n) > 0.5f * glm::length(m) && !thinTriangle(p, q, r);
      };
      const float before = std::min(triangleQuality(at(a), at(b), at(c)), triangleQuality(at(b), at(a), at(d)));
      if (_blocked[d] || glm::dot(n, _adj.normals[u]) < _flat || std::ranges::find(ring, d) != ring.end() || !keeps(at(c), at(a), at(d)) ||
          !keeps(at(d), at(b), at(c)) || std::min(triangleQuality(at(c), at(a), at(d)), triangleQuality(at(d), at(b), at(c))) <= before ||
          spanError(_g, at(c), at(d)) > std::max(_deviation, spanError(_g, at(a), at(b))))
      {
         return false;
      }
      std::ranges::copy(std::array{c, a, d}, _m.indices.begin() + 3 * t);
      std::ranges::copy(std::array{d, b, c}, _m.indices.begin() + 3 * u);
      block(c, d);
      block(a, b);
      return true;
   }

   // Merges the shortest edge of t, keeping the end where more feature lines meet.
   bool mergeShortestEdge(size_t t)
   {
      const int k = edgeBy(t, false);
      Id from = corner(t, (k + 1) % 3), to = corner(t, k);
      if (!linkValid(_m, _adj, from, to))
      {
         return false;
      }
      if (_adj.vertices[from].creases.size() > _adj.vertices[to].creases.size())
      {
         std::swap(from, to);
      }
      if (!merges(from, to))
      {
         std::swap(from, to);
         if (!merges(from, to))
         {
            return false;
         }
      }
      _parent[from] = to;
      block(from, to);
      return true;
   }

   // Moving `from` onto `to` stays within the deviation, folds nothing and
   // leaves fewer thin triangles around it than before.
   bool merges(Id from, Id to) const
   {
      if ((glm::distance(at(from), at(to)) > _deviation && planeError(_m, _adj, from, to, _deviation) > _deviation) ||
          !safeMove(_m, _adj, from, to, at(to)))
      {
         return false;
      }
      int before = 0, after = 0;
      for (size_t f : _adj.vertices[from].faces)
      {
         const Id* v = _m.indices.data() + 3 * f;
         const auto moved = [&](Id x) { return x == from ? at(to) : at(x); };
         before += thin(f);
         after += std::find(v, v + 3, to) == v + 3 && thinTriangle(moved(v[0]), moved(v[1]), moved(v[2]));
      }
      // Each edge that moves strays from the surface no more than the local
      // error, or than it did before.
      return after < before &&
             std::ranges::all_of(
                _adj.vertices[from].neighbours,
                [&](Id w) { return w == to || spanError(_g, at(to), at(w)) <= std::max(_deviation, spanError(_g, at(from), at(w))); }
             );
   }
};

// Relaxation leaves a few thin triangles where the grid meets dense feature
// lines: turn or merge them away. Returns the number of changes.
size_t removeThinTriangles(Mesh& m, const DistanceGrid& g, float angle, float deviation)
{
   size_t changes = 0;
   for (int pass = 0; pass < 4; ++pass)
   {
      const size_t done = ThinTrianglePass(m, g, angle, deviation).run();
      if (!done)
      {
         break;
      }
      changes += done;
   }
   return changes;
}

size_t relax(Mesh& m, const DistanceGrid& g, float angle, float deviation)
{
   const Adjacency adj(m, angle);
   size_t moves = 0;
   for (Id i = 0; i < m.positions.size(); ++i)
   {
      const auto& v = adj.vertices[i];
      if (v.locked || v.neighbours.empty())
      {
         continue;
      }
      auto& p = m.positions[i];
      const auto s = sampleGrid(g, p);
      if (!s || glm::length(s->gradient) < 0.25f)
      {
         continue;
      }
      V delta(0);
      for (Id j : v.neighbours)
      {
         delta += m.positions[j] - p;
      }
      delta /= float(v.neighbours.size());
      const V n = glm::normalize(s->gradient);
      const auto q = projectToSurface(g, p + 0.5f * (delta - n * glm::dot(n, delta)));
      if (q && glm::distance(p, *q) < (deviation > 0 ? std::min(deviation, 0.5f * g.cell_size) : 0.5f * g.cell_size) &&
          safeMove(m, adj, i, i, *q))
      {
         p = *q;
         ++moves;
      }
   }
   return moves;
}
}  // namespace

std::expected<RemeshResult, std::string> remesh(const DistanceGrid& g, RemeshSettings settings, Mesh mesh, std::stop_token stop)
{
   if (!std::isfinite(settings.deviation) || settings.deviation < 0 || settings.target_triangles < 4 ||
       !(settings.feature_angle > 0 && settings.feature_angle < 180) || settings.relaxation_passes < 0)
   {
      return std::unexpected("Invalid remesh settings");
   }
   if (!(g.cell_size > 0) || !std::isfinite(g.cell_size))
   {
      return std::unexpected("Invalid cell size");
   }
   size_t count = 1;
   for (int i = 0; i < 3; ++i)
   {
      if (g.size[i] < 3 || !std::isfinite(g.origin[i]) || count > g.values.size() / g.size[i])
      {
         return std::unexpected("Invalid grid dimensions");
      }
      count *= g.size[i];
   }
   if (count != g.values.size())
   {
      return std::unexpected("Incomplete grid");
   }
   for (int z = 0; z < g.size.z; z++)
   {
      for (int y = 0; y < g.size.y; y++)
      {
         for (int x = 0; x < g.size.x; x++)
         {
            const float d = g.at(x, y, z);
            if (!std::isfinite(d))
            {
               return std::unexpected("Non-finite sample");
            }
            if (d <= 0 && (!x || !y || !z || x == g.size.x - 1 || y == g.size.y - 1 || z == g.size.z - 1))
            {
               return std::unexpected("Surface reaches grid boundary");
            }
         }
      }
   }
   if (stop.stop_requested())
   {
      return std::unexpected("Cancelled");
   }
   if (mesh.indices.empty())
   {
      mesh = polygonize(g);
   }
   if (mesh.indices.size() % 3 || std::ranges::any_of(mesh.indices, [&](Id i) { return i >= mesh.positions.size(); }))
   {
      return std::unexpected("Invalid input indices");
   }
   // Near-zero crossings on different edges may round to the same float
   // position even if none of the grid samples is exactly zero.
   bool coincident = false;
   for (size_t t = 0; t < mesh.indices.size(); t += 3)
   {
      const auto* v = mesh.indices.data() + t;
      const auto& p = mesh.positions;
      if (p[v[0]] == p[v[1]] || p[v[1]] == p[v[2]] || p[v[2]] == p[v[0]])
      {
         coincident = true;
         break;
      }
   }
   if (coincident)
   {
      Mesh welded;
      std::map<std::array<float, 3>, Id> ids;
      for (size_t t = 0; t < mesh.indices.size(); t += 3)
      {
         Id face[3];
         for (int i = 0; i < 3; i++)
         {
            const V p = mesh.positions[mesh.indices[t + i]];
            auto [it, added] = ids.emplace(std::array{p.x, p.y, p.z}, static_cast<Id>(welded.positions.size()));
            if (added)
            {
               welded.positions.push_back(p);
            }
            face[i] = it->second;
         }
         if (face[0] != face[1] && face[1] != face[2] && face[0] != face[2])
         {
            welded.indices.insert(welded.indices.end(), face, face + 3);
         }
      }
      mesh = std::move(welded);
   }
   if (!mesh.isWatertight())
   {
      return std::unexpected("Expected a closed surface");
   }
   for (size_t t = 0; t < mesh.indices.size(); t += 3)
   {
      const auto* v = mesh.indices.data() + t;
      const auto& p = mesh.positions;
      const float area = glm::length(normal(p[v[0]], p[v[1]], p[v[2]]));
      if (!(area > 0) || !std::isfinite(area))
      {
         return std::unexpected("Degenerate surface");
      }
   }
   size_t collapses = 0, moves = 0;
   // Reduce, relax and rotate diagonals. Returns false when cancelled.
   auto simplify = [&](Mesh& mesh, size_t target)
   {
      float minimum = preferredQuality;
      while (settings.deviation > 0 || mesh.triangleCount() > target)
      {
         if (stop.stop_requested())
         {
            return false;
         }
         auto pass = settings;
         pass.target_triangles = target;
         const auto removed = collapse(mesh, g, pass, minimum);
         if (!removed)
         {
            // Only relax the shape preference if a pass stalls above budget.
            // Crease, topology and local surface tests still apply.
            if (settings.optimize_diagonals && mesh.triangleCount() > target && minimum > 0.04f)
            {
               minimum *= 0.65f;
               continue;
            }
            break;
         }
         collapses += removed;
         if (settings.optimize_diagonals && mesh.triangleCount() / 3 < target && removed > mesh.triangleCount() / 100)
         {
            improveDiagonals(mesh, settings.feature_angle, settings.deviation * 0.25f);
         }
      }
      for (int i = 0; i < settings.relaxation_passes; ++i)
      {
         if (stop.stop_requested())
         {
            return false;
         }
         moves += relax(mesh, g, settings.feature_angle, settings.deviation);
      }
      if (settings.optimize_diagonals)
      {
         for (int pass = 0; pass < 10; ++pass)
         {
            if (stop.stop_requested())
            {
               return false;
            }
            if (!improveDiagonals(mesh, settings.feature_angle, settings.deviation * 0.25f))
            {
               break;
            }
         }
      }
      return true;
   };
   if (!settings.optimize_diagonals)
   {
      if (!simplify(mesh, settings.target_triangles))
      {
         return std::unexpected("Cancelled");
      }
   }
   else
   {
      // Rows along feature lines cost more triangles than the fans they
      // replace. Start with a small reserve, measure what the rows need and
      // reduce the rest of the surface further until they fit.
      const auto source = mesh;
      std::vector<bool> rows;
      size_t reserve = settings.target_triangles / 50;
      for (int attempt = 0;; ++attempt)
      {
         mesh = source;
         if (!simplify(mesh, settings.target_triangles - reserve))
         {
            return std::unexpected("Cancelled");
         }
         auto supported = mesh;
         auto report = addSupportLoops(supported, g, {settings.feature_angle, SIZE_MAX});
         const size_t over =
            supported.triangleCount() > settings.target_triangles ? supported.triangleCount() - settings.target_triangles : 0;
         if (!over)
         {
            mesh = std::move(supported);
            rows = std::move(report.rows);
            break;
         }
         reserve += over + over / 10;
         if (attempt == 2 || 2 * reserve > settings.target_triangles)
         {
            // The rows that still fit go to the long rims first.
            rows = addSupportLoops(mesh, g, {settings.feature_angle, settings.target_triangles}).rows;
            break;
         }
      }
      // Even out the reduced surface between the rows so it pairs into quads
      // instead of fans.
      regularizeSurface(mesh, g, rows, {settings.feature_angle, settings.deviation});
      // Rebuild the surface between the rows as quads along a cross field.
      remeshAlongField(mesh, g, rows, {settings.feature_angle, settings.deviation, settings.target_triangles}, stop);
   }
   if (settings.optimize_diagonals && settings.deviation > 0 && settings.relaxation_passes > 0)
   {
      // Topology stays fixed. Preserve the same creases and reference normals.
      const Adjacency reference(mesh, settings.feature_angle);
      const auto original = mesh.positions;
      FlowConstraints flow;
      for (int pass = 0; pass < settings.relaxation_passes; ++pass)
      {
         if (stop.stop_requested())
         {
            return std::unexpected("Cancelled");
         }
         moves += balanceSpacing(mesh, g, settings, original, reference, flow, {});
      }
      // Fit the visible edges only after spacing has settled. Keep the
      // original displacement limits across both stages.
      if (auto paired = pairTriangles(mesh, Pairing::QuadFlow, settings.feature_angle, &flow))
      {
         const auto rows = traceRows(*paired, settings.feature_angle);
         for (int pass = 0; pass < 3 * std::min(2, settings.relaxation_passes); ++pass)
         {
            if (stop.stop_requested())
            {
               return std::unexpected("Cancelled");
            }
            moves += balanceSpacing(mesh, g, settings, original, reference, flow, rows);
         }
      }
      collapses += removeThinTriangles(mesh, g, settings.feature_angle, settings.deviation);
   }
   const bool reached = mesh.triangleCount() <= settings.target_triangles;
   return RemeshResult{std::move(mesh), reached, collapses, moves};
}

std::expected<size_t, std::string> reduceToBudget(Mesh& mesh, size_t budget, float crease, std::stop_token stop)
{
   if (stop.stop_requested())
   {
      return std::unexpected("Cancelled");
   }
   if (!mesh.isWatertight() || std::ranges::any_of(mesh.indices, [&](Id i) { return i >= mesh.positions.size(); }))
   {
      return std::unexpected("Expected closed indexed geometry for budget reduction.");
   }
   if (mesh.triangleCount() <= budget)
   {
      return mesh.triangleCount();
   }
   if (budget < 4)
   {
      return std::unexpected("A closed mesh needs at least four triangles.");
   }
   const RemeshSettings settings{budget, crease, 0};
   float quality = preferredQuality;
   while (mesh.triangleCount() > budget)
   {
      if (stop.stop_requested())
      {
         return std::unexpected("Cancelled");
      }
      if (collapse(mesh, {}, settings, quality, true))
      {
         continue;
      }
      if (quality == 0)
      {
         return std::unexpected("Cannot reach the triangle budget without breaking the mesh. Increase the budget.");
      }
      quality = 0;
   }
   if (!mesh.isWatertight())
   {
      return std::unexpected("Budget reduction did not preserve the closed surface.");
   }
   return mesh.triangleCount();
}
