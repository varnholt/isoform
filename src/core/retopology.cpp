#include "core/retopology.h"
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <map>
#include <set>
#include "core/quadweights.h"

namespace
{
using Edge = std::pair<uint32_t, uint32_t>;
struct HalfEdge
{
   uint32_t from, to, opposite;
   size_t triangle;
   bool paired = false;
};
struct Candidate
{
   double cost;
   Edge diagonal;
   size_t first, second;
   PolygonFace face;
};

// Estimate whether the common edge was a diagonal in a regular quad
// layout. Feature order matches tools/train_quad_pairs.py. All inputs are
// invariant to uniform scale, winding and exchanging the two triangles.
double diagonalProbability(const Mesh& mesh, const Candidate& candidate)
{
   std::array<glm::dvec3, 4> p, edge;
   std::array<double, 4> length;
   double perimeter = 0;
   for (int i = 0; i < 4; i++)
   {
      p[i] = mesh.positions[candidate.face.corners[i]];
   }
   for (int i = 0; i < 4; i++)
   {
      edge[i] = p[(i + 1) % 4] - p[i];
      length[i] = glm::length(edge[i]);
      perimeter += length[i];
   }
   double worst = 0, mean = 0;
   for (int i = 0; i < 4; i++)
   {
      const int j = (i + 3) % 4;
      const double cosine = std::abs(glm::dot(edge[i], edge[j])) / (length[i] * length[j]);
      worst = std::max(worst, cosine);
      mean += 0.25 * cosine;
   }
   const auto mismatch = [](double a, double b) { return std::abs(a - b) / (a + b); };
   const auto a = mismatch(length[0], length[2]), b = mismatch(length[1], length[3]);
   const auto [low, high] = std::minmax_element(length.begin(), length.end());
   const double inputs[] = {
      worst,
      mean,
      std::max(a, b),
      std::min(a, b),
      *low / *high,
      glm::distance(p[0], p[2]) / perimeter,
      glm::distance(p[1], p[3]) / perimeter,
      mismatch(glm::length(glm::cross(edge[0], edge[1])), glm::length(glm::cross(edge[2], edge[3])))
   };
   double logit = quadweights::bias;
   for (const auto& neuron : quadweights::neurons)
   {
      double sum = neuron[8];
      for (int i = 0; i < 8; i++)
      {
         sum += neuron[i] * inputs[i];
      }
      logit += neuron[9] * std::tanh(sum);
   }
   return 1. / (1. + std::exp(-logit));
}

// Prefer right angles, similar edge lengths and a flat join. Reject reflex
// corners in the projection onto the average tangent plane.
double score(const Mesh& mesh, const PolygonFace& face, glm::dvec3 a, glm::dvec3 b, bool flow)
{
   const double alignment = glm::dot(a, b);
   if (alignment < std::cos(glm::radians(25.0)))
   {
      return -1;
   }
   double shortest = 1e100, longest = 0, worst = 0;
   const auto& v = face.corners;
   for (int i = 0; i < 4; ++i)
   {
      const glm::dvec3 p = mesh.positions[v[i]];
      const auto next = glm::dvec3(mesh.positions[v[(i + 1) % 4]]) - p;
      const auto prev = glm::dvec3(mesh.positions[v[(i + 3) % 4]]) - p;
      if (glm::dot(glm::cross(next, prev), a + b) <= 0)
      {
         return -1;
      }
      const auto length = glm::length(next);
      shortest = std::min(shortest, length);
      longest = std::max(longest, length);
      worst = std::max(worst, std::abs(glm::dot(glm::normalize(next), glm::normalize(prev))));
   }
   // A narrow, straight bevel strip is useful even with a high aspect ratio.
   const bool strip = flow && worst < 0.15 && alignment > 0.999;
   if ((!strip && longest > 3 * shortest) || worst > std::cos(glm::radians(40.0)))
   {
      return -1;
   }
   return worst + (1 - shortest / longest) + 2 * (1 - alignment);
}
// A tangent direction represents four equivalent axes (+/-u, +/-v).
// Transport it across each shared edge by preserving the components along
// and perpendicular to that edge. Feature lines seed the field on both sides.
struct Frame
{
   using V = glm::dvec3;
   struct Link
   {
      size_t other;
      V axis;
   };
   V u{0}, guide{0};
   double weight = 0;
   double area = 0;
   std::vector<Link> links;
};

Frame::V closestAxis(Frame::V axis, Frame::V normal, Frame::V reference)
{
   auto second = glm::cross(normal, axis);
   if (std::abs(glm::dot(second, reference)) > std::abs(glm::dot(axis, reference)))
   {
      axis = second;
   }
   return glm::dot(axis, reference) < 0 ? -axis : axis;
}

void alignPairs(const Mesh& mesh, const std::vector<Frame::V>& normals, std::vector<Frame>& frames, std::vector<Candidate>& candidates)
{
   using V = Frame::V;
   std::vector<V> next(frames.size());
   for (int pass = 0; pass < 12; pass++)
   {
      for (size_t t = 0; t < frames.size(); t++)
      {
         auto& f = frames[t];
         auto sum = f.u + f.weight * closestAxis(f.guide, normals[t], f.u);
         for (const auto& link : f.links)
         {
            auto e = link.axis;
            const auto v = frames[link.other].u;
            auto transported = e * glm::dot(v, e) + glm::cross(normals[t], e) * glm::dot(v, glm::cross(normals[link.other], e));
            sum += closestAxis(transported, normals[t], f.u);
         }
         next[t] = glm::normalize(sum);
      }
      for (size_t t = 0; t < frames.size(); t++)
      {
         frames[t].u = next[t];
      }
   }
   for (auto& c : candidates)
   {
      // Prefer merges that absorb small triangles instead of making a
      // large face next to a small one. Links already exclude hard creases.
      const double combined = frames[c.first].area + frames[c.second].area;
      for (auto t : {c.first, c.second})
      {
         for (const auto& link : frames[t].links)
         {
            if (link.other == c.first || link.other == c.second)
            {
               continue;
            }
            const double excess = std::max(0., std::log(combined / (3. * frames[link.other].area)));
            c.cost += 0.6 * excess * excess;
         }
      }
      for (int i = 0; i < 4; i++)
      {
         const auto t = i < 2 ? c.second : c.first;
         const auto& ids = c.face.corners;
         auto e = glm::normalize(V(mesh.positions[ids[(i + 1) % 4]]) - V(mesh.positions[ids[i]]));
         const double d = glm::dot(e, closestAxis(frames[t].u, normals[t], e));
         c.cost += 0.65 * (1 - d * d);
      }
   }
}
}  // namespace

std::expected<PolygonMesh, std::string> pairTriangles(const Mesh& mesh, Pairing method, float creaseDegrees, FlowConstraints* constraints)
{
   const bool quadFlow = method != Pairing::Geometric;
   if (mesh.indices.size() % 3)
   {
      return std::unexpected("Incomplete triangle");
   }
   std::map<Edge, HalfEdge> edges;
   std::set<std::array<uint32_t, 3>> seen;
   std::vector<glm::dvec3> normals;
   std::vector<Candidate> candidates;
   std::vector<Frame> frames(quadFlow ? mesh.triangleCount() : 0);
   const double crease = std::cos(glm::radians(double(creaseDegrees)));
   auto guide = [&](size_t t, Frame::V axis, double weight)
   {
      if (weight > frames[t].weight)
      {
         frames[t].guide = axis;
         frames[t].weight = weight;
      }
   };
   for (size_t t = 0; t < mesh.triangleCount(); ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      std::array<uint32_t, 3> key{v[0], v[1], v[2]};
      std::sort(key.begin(), key.end());
      if (key.back() >= mesh.positions.size())
      {
         return std::unexpected("Invalid vertex index");
      }
      if (!seen.insert(key).second)
      {
         return std::unexpected("Duplicate triangle");
      }
      const glm::dvec3 p = mesh.positions[v[0]];
      const auto n = glm::cross(glm::dvec3(mesh.positions[v[1]]) - p, glm::dvec3(mesh.positions[v[2]]) - p);
      const auto length = glm::length(n);
      if (!std::isfinite(length) || length == 0)
      {
         return std::unexpected("Invalid triangle area");
      }
      normals.push_back(n / length);
      if (quadFlow)
      {
         frames[t].area = length * 0.5;
         // Start along the shorter leg, avoiding the diagonal of regular cells.
         double best = INFINITY;
         for (int i = 0; i < 3; i++)
         {
            const auto e = glm::dvec3(mesh.positions[v[i]]) - glm::dvec3(mesh.positions[v[(i + 1) % 3]]);
            if (glm::length(e) < best)
            {
               best = glm::length(e);
               frames[t].u = e / best;
            }
         }
      }
      for (int i = 0; i < 3; ++i)
      {
         const HalfEdge h{v[i], v[(i + 1) % 3], v[(i + 2) % 3], t};
         const Edge edge = std::minmax(h.from, h.to);
         auto [it, inserted] = edges.emplace(edge, h);
         if (inserted)
         {
            continue;
         }
         auto& old = it->second;
         if (old.paired)
         {
            return std::unexpected("Non-manifold edge");
         }
         if (old.from == h.from)
         {
            return std::unexpected("Inconsistent winding");
         }
         old.paired = true;
         if (quadFlow)
         {
            const auto axis = glm::normalize(glm::dvec3(mesh.positions[h.from]) - glm::dvec3(mesh.positions[h.to]));
            const double alignment = glm::dot(normals[t], normals[old.triangle]);
            if (alignment < crease)
            {
               guide(t, axis, 10);
               guide(old.triangle, axis, 10);
               continue;
            }
            frames[t].links.push_back({old.triangle, axis});
            frames[old.triangle].links.push_back({t, axis});
            const double curvature = std::min(2., 20 * (1 - alignment));
            guide(t, axis, curvature);
            guide(old.triangle, axis, curvature);
         }
         PolygonFace face{{old.from, h.opposite, old.to, old.opposite}};
         const double cost = score(mesh, face, normals[old.triangle], normals[t], quadFlow);
         if (cost >= 0)
         {
            candidates.push_back({cost, edge, old.triangle, t, face});
         }
      }
   }
   if (quadFlow)
   {
      for (const auto& [key, h] : edges)
      {
         if (!h.paired)
         {
            guide(h.triangle, glm::normalize(glm::dvec3(mesh.positions[h.from]) - glm::dvec3(mesh.positions[h.to])), 10);
         }
      }
      alignPairs(mesh, normals, frames, candidates);
      if (method == Pairing::NeuralQuadFlow)
      {
         for (auto& c : candidates)
         {
            c.cost += 1.5 * (1. - diagonalProbability(mesh, c));
         }
      }
   }
   std::sort(
      candidates.begin(),
      candidates.end(),
      [](const Candidate& a, const Candidate& b) { return a.cost == b.cost ? a.diagonal < b.diagonal : a.cost < b.cost; }
   );
   PolygonMesh result{mesh.positions, {}};
   if (constraints)
   {
      constraints->assign(mesh.positions.size(), {});
   }
   std::vector<bool> used(mesh.triangleCount());
   for (const auto& c : candidates)
   {
      if (used[c.first] || used[c.second])
      {
         continue;
      }
      used[c.first] = used[c.second] = true;
      result.faces.push_back(c.face);
      if (constraints && quadFlow)
      {
         // Fit a rectangle to the four boundary directions. Blend its
         // axes with the crease-guided frames on both sides of the diagonal.
         const auto& v = c.face.corners;
         const auto n = glm::normalize(normals[c.first] + normals[c.second]);
         auto edge = [&](int j) { return glm::normalize(glm::dvec3(mesh.positions[v[(j + 1) % 4]]) - glm::dvec3(mesh.positions[v[j]])); };
         auto u = edge(0) - edge(2) + glm::cross(edge(1) - edge(3), n);
         const auto ref = glm::normalize(u);
         for (auto t : {c.first, c.second})
         {
            u += closestAxis(frames[t].u, normals[t], ref);
         }
         const auto across = glm::normalize(glm::cross(n, u));
         const auto along = glm::cross(across, n);
         for (int j = 0; j < 4; ++j)
         {
            const auto a = v[j], b = v[(j + 1) % 4];
            const glm::vec3 direction(j % 2 ? along : across);
            (*constraints)[a].push_back({b, direction});
            (*constraints)[b].push_back({a, direction});
         }
      }
   }
   for (size_t t = 0; t < used.size(); ++t)
   {
      if (used[t])
      {
         continue;
      }
      const auto* v = mesh.indices.data() + 3 * t;
      result.faces.push_back({{v[0], v[1], v[2], v[2]}});
   }
   return result;
}

Mesh PolygonMesh::triangulate() const
{
   Mesh result{positions, {}};
   for (const auto& face : faces)
   {
      const auto& v = face.corners;
      result.indices.insert(result.indices.end(), {v[0], v[1], v[2]});
      if (face.quad())
      {
         result.indices.insert(result.indices.end(), {v[0], v[2], v[3]});
      }
   }
   return result;
}
