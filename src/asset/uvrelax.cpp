#include "asset/uvrelax.h"

#include <Eigen/SparseCholesky>
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>

namespace
{
// obtuse corners give negative cotangent weights, which can make the system indefinite; a small floor keeps it solvable
constexpr double min_cotangent = 1e-3;
constexpr double max_cotangent = 1e3;
// how strongly one corner of each piece is held where it is, so the chart cannot drift (the system is otherwise singular)
constexpr double pin_weight = 1e8;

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
   for (int iteration = 0; iteration < iterations; ++iteration)
   {
      right_x.setZero();
      right_y.setZero();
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
         uvs[static_cast<std::size_t>(v)] = glm::vec2(static_cast<float>(x[v]), static_cast<float>(y[v]));
      }
   }
}
