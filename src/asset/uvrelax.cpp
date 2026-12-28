#include "asset/uvrelax.h"

#include <Eigen/SparseCholesky>
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>

namespace
{
// obtuse corners give negative cotangent weights, which can make the system indefinite; a small floor keeps it solvable
constexpr double min_cotangent = 1e-3;
constexpr double max_cotangent = 1e3;
// how strongly one corner of each piece is held where it is, so the chart cannot drift (the system is otherwise singular)
constexpr double pin_weight = 1e8;
// every corner is held at its start this weakly, far below any edge's weight: a corner that touches only triangles
// without area (no edge weight at all) then stays where it is instead of making the whole chart's solve fail
constexpr double start_weight = 1e-8;
// an untangled corner moves until each of its triangles has at least this share of its true area, or as close to it as
// it can get
constexpr double min_area_share = 0.1;
// a triangle with less than this share of its true area is untangled too: it lies almost flat
constexpr double squashed_share = 0.01;
// untangling: how often the corners of turned over triangles move at most, and how finely each finds its best place
constexpr int untangle_sweeps = 100;
constexpr int untangle_bisections = 30;

struct FlatTriangle
{
   std::array<glm::dvec2, 3> corners;  //!< the triangle laid flat with its own lengths
   std::array<double, 3> weights{};    //!< half the cotangent at each corner, for the edge opposite it
};

FlatTriangle flatten(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
{
   FlatTriangle flat;
   const glm::dvec3 e1 = glm::dvec3(b) - glm::dvec3(a);
   const glm::dvec3 e2 = glm::dvec3(c) - glm::dvec3(a);
   const double length = glm::length(e1);
   const double area2 = glm::length(glm::cross(e1, e2));
   if ((length <= 0.0) || (area2 <= 1e-12))
   {
      return flat;
   }
   flat.corners = {glm::dvec2(0.0), glm::dvec2(length, 0.0), glm::dvec2(glm::dot(e2, e1) / length, area2 / length)};
   for (int i = 0; i < 3; ++i)
   {
      const glm::dvec2 u = flat.corners[(i + 1) % 3] - flat.corners[i];
      const glm::dvec2 v = flat.corners[(i + 2) % 3] - flat.corners[i];
      flat.weights[i] = 0.5 * std::clamp(glm::dot(u, v) / area2, min_cotangent, max_cotangent);
   }
   return flat;
}
double doubleArea(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c)
{
   return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool turnedOver(const std::vector<std::uint32_t>& triangles, const std::vector<glm::dvec2>& uvs, std::size_t t)
{
   return doubleArea(uvs[triangles[3 * t]], uvs[triangles[3 * t + 1]], uvs[triangles[3 * t + 2]]) <= 0.0;
}

/// true when a triangle lies turned over or almost flat: a share of its true area below squashed_share
bool squashed(
   const std::vector<std::uint32_t>& triangles,
   const std::vector<double>& true_area2,
   const std::vector<glm::dvec2>& uvs,
   std::size_t t
)
{
   return doubleArea(uvs[triangles[3 * t]], uvs[triangles[3 * t + 1]], uvs[triangles[3 * t + 2]]) < squashed_share * true_area2[t];
}

/// clips a convex polygon to the half-plane dot(p, normal) >= offset
std::vector<glm::dvec2> clip(const std::vector<glm::dvec2>& polygon, const glm::dvec2& normal, double offset)
{
   std::vector<glm::dvec2> clipped;
   for (std::size_t i = 0; i < polygon.size(); ++i)
   {
      const glm::dvec2& a = polygon[i];
      const glm::dvec2& b = polygon[(i + 1) % polygon.size()];
      const double da = glm::dot(a, normal) - offset;
      const double db = glm::dot(b, normal) - offset;
      if (da >= 0.0)
      {
         clipped.push_back(a);
      }
      if ((da >= 0.0) != (db >= 0.0))
      {
         clipped.push_back(a + (da / (da - db)) * (b - a));
      }
   }
   return clipped;
}

/// moves corner v to where the worst of its triangles is as large as it can be (its area as a share of its true area),
/// no further than reach from its place (Freitag and Plassmann 2000): each triangle is a half-plane for v, and the best share is
/// found by bisection over the half-planes' common part
void untangleCorner(
   std::uint32_t v,
   const std::vector<std::uint32_t>& triangles,
   const std::vector<double>& true_area2,
   const std::vector<std::uint32_t>& around,
   double reach,
   std::vector<glm::dvec2>& uvs
)
{
   struct HalfPlane
   {
      glm::dvec2 normal;  //!< doubled area of the triangle = dot(v, normal) - offset
      double offset = 0.0;
      double area2 = 0.0;
   };
   std::vector<HalfPlane> planes;
   for (const auto t : around)
   {
      const auto* corner = &triangles[3 * t];
      const int slot = (corner[0] == v) ? 0 : ((corner[1] == v) ? 1 : 2);
      const glm::dvec2 a = uvs[corner[(slot + 1) % 3]];
      const glm::dvec2 b = uvs[corner[(slot + 2) % 3]];
      // doubled area of (v, a, b) = cross(a - v, b - v) = dot(v, (a.y - b.y, b.x - a.x)) + cross(a, b)
      planes.push_back({glm::dvec2(a.y - b.y, b.x - a.x), -(a.x * b.y - a.y * b.x), std::max(true_area2[t], 1e-12)});
   }
   const glm::dvec2 p = uvs[v];
   const std::vector<glm::dvec2> box{
      p + glm::dvec2(-reach, -reach), p + glm::dvec2(reach, -reach), p + glm::dvec2(reach, reach), p + glm::dvec2(-reach, reach)
   };
   const auto feasible = [&](double share)
   {
      auto polygon = box;
      for (const auto& plane : planes)
      {
         polygon = clip(polygon, plane.normal, plane.offset + share * plane.area2);
         if (polygon.empty())
         {
            break;
         }
      }
      return polygon;
   };
   double low = std::numeric_limits<double>::max();
   for (const auto& plane : planes)
   {
      low = std::min(low, (glm::dot(p, plane.normal) - plane.offset) / plane.area2);
   }
   if (low >= min_area_share)
   {
      return;
   }
   // the largest share every triangle round v can have, but no more than min_area_share, so v moves no further than needed
   double high = min_area_share;
   if (feasible(high).size() >= 3)
   {
      low = high;
   }
   for (int step = 0; (step < untangle_bisections) && (low < high); ++step)
   {
      const double middle = 0.5 * (low + high);
      ((feasible(middle).size() >= 3) ? low : high) = middle;
   }
   const auto polygon = feasible(low);
   if (polygon.size() < 3)
   {
      return;
   }
   // the closest point of that region
   bool inside = true;
   glm::dvec2 closest = p;
   double distance = std::numeric_limits<double>::max();
   for (std::size_t i = 0; i < polygon.size(); ++i)
   {
      const glm::dvec2& a = polygon[i];
      const glm::dvec2& b = polygon[(i + 1) % polygon.size()];
      inside = inside && (doubleArea(a, b, p) >= 0.0);
      const glm::dvec2 edge = b - a;
      const double along = std::clamp(glm::dot(p - a, edge) / std::max(glm::dot(edge, edge), 1e-300), 0.0, 1.0);
      const glm::dvec2 q = a + along * edge;
      if (glm::length(q - p) < distance)
      {
         distance = glm::length(q - p);
         closest = q;
      }
   }
   uvs[v] = inside ? p : closest;
}

/// moves the corners of triangles that lie turned over or almost flat, and their neighbours where that is not enough,
/// until none does
void untangle(const std::vector<std::uint32_t>& triangles, const std::vector<double>& true_area2, std::vector<glm::dvec2>& uvs)
{
   const std::size_t triangle_count = triangles.size() / 3;
   std::vector<std::vector<std::uint32_t>> around(uvs.size());
   for (std::uint32_t t = 0; t < triangle_count; ++t)
   {
      for (int i = 0; i < 3; ++i)
      {
         around[triangles[3 * t + static_cast<std::uint32_t>(i)]].push_back(t);
      }
   }
   // how far a corner may move in one sweep: as far as its farthest neighbour lay before untangling
   std::vector<double> reach(uvs.size(), 0.0);
   for (std::uint32_t t = 0; t < triangle_count; ++t)
   {
      for (int i = 0; i < 3; ++i)
      {
         const auto v = triangles[3 * t + static_cast<std::uint32_t>(i)];
         const auto w = triangles[3 * t + static_cast<std::uint32_t>(i + 1) % 3];
         reach[v] = std::max(reach[v], glm::length(uvs[v] - uvs[w]));
         reach[w] = std::max(reach[w], glm::length(uvs[v] - uvs[w]));
      }
   }
   std::vector<bool> free(uvs.size(), false);
   for (int sweep = 0; sweep < untangle_sweeps; ++sweep)
   {
      bool tangled = false;
      for (std::uint32_t t = 0; t < triangle_count; ++t)
      {
         if (squashed(triangles, true_area2, uvs, t))
         {
            tangled = true;
            for (int i = 0; i < 3; ++i)
            {
               const auto v = triangles[3 * t + static_cast<std::uint32_t>(i)];
               // a corner that was already free and is still tangled frees its neighbours
               if (free[v])
               {
                  for (const auto other : around[v])
                  {
                     for (int j = 0; j < 3; ++j)
                     {
                        free[triangles[3 * other + static_cast<std::uint32_t>(j)]] = true;
                     }
                  }
               }
               free[v] = true;
            }
         }
      }
      if (!tangled)
      {
         return;
      }
      for (std::uint32_t v = 0; v < uvs.size(); ++v)
      {
         if (free[v])
         {
            untangleCorner(v, triangles, true_area2, around[v], reach[v], uvs);
         }
      }
   }
}
}  // namespace

void relaxAsRigidAsPossible(
   const std::vector<glm::vec3>& positions,
   const std::vector<std::uint32_t>& triangles,
   std::vector<glm::vec2>& uvs,
   int iterations
)
{
   const auto count = static_cast<Eigen::Index>(uvs.size());
   const std::size_t triangle_count = triangles.size() / 3;
   if ((count < 3) || (triangle_count == 0))
   {
      return;
   }
   std::vector<FlatTriangle> flats(triangle_count);
   std::vector<Eigen::Triplet<double>> entries;
   for (std::size_t t = 0; t < triangle_count; ++t)
   {
      const auto* corner = &triangles[3 * t];
      flats[t] = flatten(positions[corner[0]], positions[corner[1]], positions[corner[2]]);
      for (int i = 0; i < 3; ++i)
      {
         const auto j = static_cast<int>(corner[(i + 1) % 3]);
         const auto k = static_cast<int>(corner[(i + 2) % 3]);
         const double w = flats[t].weights[i];
         entries.emplace_back(j, j, w);
         entries.emplace_back(k, k, w);
         entries.emplace_back(j, k, -w);
         entries.emplace_back(k, j, -w);
      }
   }
   // one held corner per connected piece, so no piece can drift
   std::vector<int> piece(uvs.size());
   for (std::size_t v = 0; v < piece.size(); ++v)
   {
      piece[v] = static_cast<int>(v);
   }
   const auto root = [&](int v)
   {
      while (piece[static_cast<std::size_t>(v)] != v)
      {
         v = piece[static_cast<std::size_t>(v)] = piece[static_cast<std::size_t>(piece[static_cast<std::size_t>(v)])];
      }
      return v;
   };
   for (std::size_t i = 0; i < triangles.size(); ++i)
   {
      piece[static_cast<std::size_t>(root(static_cast<int>(triangles[i])))] = root(static_cast<int>(triangles[(i / 3) * 3 + (i + 1) % 3]));
   }
   for (Eigen::Index v = 0; v < count; ++v)
   {
      entries.emplace_back(static_cast<int>(v), static_cast<int>(v), start_weight);
   }
   const std::vector<glm::vec2> start = uvs;
   std::vector<std::size_t> pinned;
   for (std::size_t v = 0; v < piece.size(); ++v)
   {
      if (root(static_cast<int>(v)) == static_cast<int>(v))
      {
         pinned.push_back(v);
         entries.emplace_back(static_cast<int>(v), static_cast<int>(v), pin_weight);
      }
   }
   Eigen::SparseMatrix<double> laplacian(count, count);
   laplacian.setFromTriplets(entries.begin(), entries.end());
   Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(laplacian);
   if (solver.info() != Eigen::Success)
   {
      return;
   }
   std::vector<glm::dvec2> held;
   for (const auto v : pinned)
   {
      held.emplace_back(uvs[v]);
   }
   Eigen::VectorXd right_x(count);
   Eigen::VectorXd right_y(count);
   std::vector<glm::dvec2> relaxed(uvs.begin(), uvs.end());
   for (int iteration = 0; iteration < iterations; ++iteration)
   {
      for (Eigen::Index v = 0; v < count; ++v)
      {
         right_x[v] = start_weight * start[static_cast<std::size_t>(v)].x;
         right_y[v] = start_weight * start[static_cast<std::size_t>(v)].y;
      }
      for (std::size_t i = 0; i < pinned.size(); ++i)
      {
         right_x[static_cast<Eigen::Index>(pinned[i])] = pin_weight * held[i].x;
         right_y[static_cast<Eigen::Index>(pinned[i])] = pin_weight * held[i].y;
      }
      for (std::size_t t = 0; t < triangle_count; ++t)
      {
         const auto* corner = &triangles[3 * t];
         const auto& flat = flats[t];
         // the turn that fits the flat triangle onto its current coordinates best (2D Procrustes)
         double s00 = 0.0, s01 = 0.0, s10 = 0.0, s11 = 0.0;
         for (int i = 0; i < 3; ++i)
         {
            const int j = (i + 1) % 3;
            const int k = (i + 2) % 3;
            const glm::dvec2 u = glm::dvec2(uvs[corner[j]]) - glm::dvec2(uvs[corner[k]]);
            const glm::dvec2 x = flat.corners[j] - flat.corners[k];
            s00 += flat.weights[i] * u.x * x.x;
            s01 += flat.weights[i] * u.x * x.y;
            s10 += flat.weights[i] * u.y * x.x;
            s11 += flat.weights[i] * u.y * x.y;
         }
         const double angle = std::atan2(s10 - s01, s00 + s11);
         const double c = std::cos(angle);
         const double s = std::sin(angle);
         for (int i = 0; i < 3; ++i)
         {
            const int j = (i + 1) % 3;
            const int k = (i + 2) % 3;
            const glm::dvec2 x = flat.corners[j] - flat.corners[k];
            const glm::dvec2 turned(c * x.x - s * x.y, s * x.x + c * x.y);
            const double w = flat.weights[i];
            right_x[corner[j]] += w * turned.x;
            right_y[corner[j]] += w * turned.y;
            right_x[corner[k]] -= w * turned.x;
            right_y[corner[k]] -= w * turned.y;
         }
      }
      const Eigen::VectorXd x = solver.solve(right_x);
      const Eigen::VectorXd y = solver.solve(right_y);
      for (Eigen::Index v = 0; v < count; ++v)
      {
         relaxed[static_cast<std::size_t>(v)] = glm::dvec2(x[v], y[v]);
         uvs[static_cast<std::size_t>(v)] = glm::vec2(relaxed[static_cast<std::size_t>(v)]);
      }
   }

   // the relaxation does not stop triangles from turning over: where the start is folded (a part's coordinates reach
   // over its neighbours' surface) and slivers barely resist, a few stay so; their corners move until none does
   std::vector<double> true_area2(triangle_count);
   for (std::size_t t = 0; t < triangle_count; ++t)
   {
      true_area2[t] = flats[t].corners[1].x * flats[t].corners[2].y;
   }
   untangle(triangles, true_area2, relaxed);
   for (std::size_t v = 0; v < uvs.size(); ++v)
   {
      uvs[v] = glm::vec2(relaxed[v]);
   }
}
