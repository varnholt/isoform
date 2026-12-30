#include "core/regionsurface.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <utility>

namespace seamproto
{
namespace
{
/// \brief the weights of a triangle's corners that give its closest point to p.
glm::vec3 closestWeights(glm::vec3 p, glm::vec3 a, glm::vec3 b, glm::vec3 c)
{
   const auto alongEdge = [&](glm::vec3 from, glm::vec3 to)
   {
      const float squared = glm::dot(to - from, to - from);
      return squared > 0.0f ? std::clamp(glm::dot(p - from, to - from) / squared, 0.0f, 1.0f) : 0.0f;
   };

   const glm::vec3 normal = glm::cross(b - a, c - a);
   const float normalSquared = glm::dot(normal, normal);
   if (normalSquared > 0.0f)
   {
      const float atB = glm::dot(glm::cross(p - a, c - a), normal) / normalSquared;
      const float atC = glm::dot(glm::cross(b - a, p - a), normal) / normalSquared;
      if ((atB >= 0.0f) && (atC >= 0.0f) && (atB + atC <= 1.0f))
      {
         return {1.0f - atB - atC, atB, atC};
      }
   }

   const float ab = alongEdge(a, b);
   const float bc = alongEdge(b, c);
   const float ca = alongEdge(c, a);
   const std::array<glm::vec3, 3> candidates{{{1.0f - ab, ab, 0.0f}, {0.0f, 1.0f - bc, bc}, {ca, 0.0f, 1.0f - ca}}};
   const auto squaredDistance = [&](glm::vec3 w)
   {
      const glm::vec3 apart = w.x * a + w.y * b + w.z * c - p;
      return glm::dot(apart, apart);
   };
   return *std::ranges::min_element(candidates, {}, squaredDistance);
}

float squaredDistanceToBox(glm::vec3 p, glm::vec3 low, glm::vec3 high)
{
   const glm::vec3 outside = glm::max(glm::max(low - p, p - high), glm::vec3{0.0f});
   return glm::dot(outside, outside);
}
}  // namespace

TriangleTree::TriangleTree(std::vector<glm::vec3> positions, std::vector<Triangle> triangles)
    : _positions(std::move(positions)), _triangles(std::move(triangles)), _order(_triangles.size())
{
   std::iota(_order.begin(), _order.end(), std::size_t{0});
   addNode(0, _order.size());
}

std::size_t TriangleTree::addNode(std::size_t first, std::size_t last)
{
   constexpr std::size_t trianglesPerLeaf = 4;

   glm::vec3 low{std::numeric_limits<float>::max()};
   glm::vec3 high = -low;
   for (std::size_t k = first; k < last; ++k)
   {
      for (const uint32_t v : _triangles[_order[k]])
      {
         low = glm::min(low, _positions[v]);
         high = glm::max(high, _positions[v]);
      }
   }
   const std::size_t index = _nodes.size();
   _nodes.push_back({low, high, first, last - first});
   if (last - first <= trianglesPerLeaf)
   {
      return index;
   }

   const glm::vec3 size = high - low;
   const int axis = (size.x >= size.y) && (size.x >= size.z) ? 0 : (size.y >= size.z ? 1 : 2);
   const auto place = [&](std::size_t t)
   { return _positions[_triangles[t][0]][axis] + _positions[_triangles[t][1]][axis] + _positions[_triangles[t][2]][axis]; };
   const std::size_t half = first + (last - first) / 2;
   const auto at = [&](std::size_t k) { return _order.begin() + static_cast<std::ptrdiff_t>(k); };
   std::nth_element(at(first), at(half), at(last), [&](std::size_t a, std::size_t b) { return place(a) < place(b); });

   addNode(first, half);
   const std::size_t second = addNode(half, last);
   _nodes[index].first = second;
   _nodes[index].count = 0;
   return index;
}

TriangleTree::Hit TriangleTree::closest(glm::vec3 p) const
{
   Hit best;
   float bestSquared = std::numeric_limits<float>::max();
   searchNode(0, p, bestSquared, best);
   return best;
}

void TriangleTree::searchNode(std::size_t node, glm::vec3 p, float& bestSquared, Hit& best) const
{
   const Node& here = _nodes[node];
   if (squaredDistanceToBox(p, here.low, here.high) >= bestSquared)
   {
      return;
   }
   if (here.count == 0)
   {
      std::array<std::size_t, 2> children{node + 1, here.first};
      const auto distanceTo = [&](std::size_t child) { return squaredDistanceToBox(p, _nodes[child].low, _nodes[child].high); };
      if (distanceTo(children[1]) < distanceTo(children[0]))
      {
         std::swap(children[0], children[1]);
      }
      searchNode(children[0], p, bestSquared, best);
      searchNode(children[1], p, bestSquared, best);
      return;
   }
   for (std::size_t k = here.first; k < here.first + here.count; ++k)
   {
      const auto& [a, b, c] = _triangles[_order[k]];
      const glm::vec3 weights = closestWeights(p, _positions[a], _positions[b], _positions[c]);
      const glm::vec3 point = weights.x * _positions[a] + weights.y * _positions[b] + weights.z * _positions[c];
      const float squared = glm::dot(point - p, point - p);
      if (squared < bestSquared)
      {
         bestSquared = squared;
         best = {_order[k], weights, point};
      }
   }
}

RegionMesh meshOfRegion(const PartSurface& surface, const SeamNetwork& network, const Region& region)
{
   RegionMesh mesh;
   std::map<uint32_t, uint32_t> renumbered;
   for (const std::size_t t : region.triangles)
   {
      Triangle triangle{};
      for (std::size_t i = 0; i < 3; ++i)
      {
         const uint32_t v = surface.triangles[t][i];
         const auto [found, isNew] = renumbered.emplace(v, static_cast<uint32_t>(mesh.positions.size()));
         if (isNew)
         {
            mesh.positions.push_back(surface.positions[v]);
         }
         triangle[i] = found->second;
      }
      mesh.triangles.push_back(triangle);
   }
   for (const auto& outline : region.outlines)
   {
      std::vector<uint32_t> loop;
      for (const auto& use : outline)
      {
         auto vertices = network.seams[use.seam].vertices;
         if (network.seams[use.seam].isClosed)
         {
            vertices.push_back(vertices.front());
         }
         if (use.isReversed)
         {
            std::ranges::reverse(vertices);
         }
         for (std::size_t k = 0; k + 1 < vertices.size(); ++k)
         {
            loop.push_back(renumbered.at(vertices[k]));
         }
      }
      mesh.outlines.push_back(std::move(loop));
   }
   return mesh;
}

float areaOf(const RegionMesh& mesh)
{
   float area = 0.0f;
   for (const auto& [a, b, c] : mesh.triangles)
   {
      area += 0.5f * glm::length(glm::cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]));
   }
   return area;
}

std::vector<float> turnsAlongLoop(const std::vector<glm::vec3>& loop)
{
   std::vector<float> turns{0.0f};
   for (std::size_t k = 0; k < loop.size(); ++k)
   {
      turns.push_back(turns.back() + glm::distance(loop[k], loop[(k + 1) % loop.size()]));
   }
   const float length = turns.back();
   turns.pop_back();
   for (float& turn : turns)
   {
      turn *= 2.0f * std::numbers::pi_v<float> / length;
   }
   return turns;
}

std::vector<glm::vec2> flatten(const RegionMesh& mesh, const std::vector<glm::vec2>& outlinePlaces)
{
   constexpr double smallestWeight = 0.05;  // of an edge between two triangles; an equilateral pair has 1.15
   constexpr double largestWeight = 20.0;
   constexpr double solvedShare = 1.0e-20;  // of the squared error at the start

   const std::size_t count = mesh.positions.size();
   std::map<std::pair<uint32_t, uint32_t>, double> weightByEdge;
   for (const auto& triangle : mesh.triangles)
   {
      for (std::size_t i = 0; i < 3; ++i)
      {
         const uint32_t a = triangle[i];
         const uint32_t b = triangle[(i + 1) % 3];
         const glm::dvec3 toA = mesh.positions[a] - mesh.positions[triangle[(i + 2) % 3]];
         const glm::dvec3 toB = mesh.positions[b] - mesh.positions[triangle[(i + 2) % 3]];
         const double sine = std::max(glm::length(glm::cross(toA, toB)), std::numeric_limits<double>::min());
         weightByEdge[std::minmax(a, b)] += glm::dot(toA, toB) / sine;
      }
   }
   std::vector<std::vector<std::pair<uint32_t, double>>> neighbours(count);
   std::vector<double> weightSum(count, 0.0);
   for (const auto& [edge, cotangents] : weightByEdge)
   {
      const double weight = std::clamp(cotangents, smallestWeight, largestWeight);
      neighbours[edge.first].emplace_back(edge.second, weight);
      neighbours[edge.second].emplace_back(edge.first, weight);
      weightSum[edge.first] += weight;
      weightSum[edge.second] += weight;
   }

   using Values = std::vector<glm::dvec2>;
   Values position(count, glm::dvec2{0.0});
   std::vector<bool> isPinned(count, false);
   const auto& outline = mesh.outlines.front();
   for (std::size_t k = 0; k < outline.size(); ++k)
   {
      isPinned[outline[k]] = true;
      position[outline[k]] = outlinePlaces[k];
   }

   // Conjugate gradients, with every row divided by its weight sum; the two coordinates are solved side by side.
   const auto pull = [&](const Values& at)
   {
      Values result(count, glm::dvec2{0.0});
      for (std::size_t v = 0; v < count; ++v)
      {
         if (!isPinned[v])
         {
            for (const auto& [neighbour, weight] : neighbours[v])
            {
               result[v] += weight * (at[v] - at[neighbour]);
            }
         }
      }
      return result;
   };
   const auto product = [&](const Values& a, const Values& b)
   {
      glm::dvec2 sum{0.0};
      for (std::size_t v = 0; v < count; ++v)
      {
         sum += a[v] * b[v];
      }
      return sum;
   };
   const auto scaled = [&](Values values)
   {
      for (std::size_t v = 0; v < count; ++v)
      {
         values[v] /= weightSum[v];
      }
      return values;
   };
   const auto ratio = [](glm::dvec2 a, glm::dvec2 b) { return glm::dvec2{b.x > 0.0 ? a.x / b.x : 0.0, b.y > 0.0 ? a.y / b.y : 0.0}; };

   Values residual = pull(position);
   for (auto& r : residual)
   {
      r = -r;
   }
   Values direction = scaled(residual);
   glm::dvec2 error = product(residual, direction);
   const double solved = solvedShare * (error.x + error.y);
   for (std::size_t step = 0; (step < 2 * count) && (error.x + error.y > solved); ++step)
   {
      const Values change = pull(direction);
      const glm::dvec2 length = ratio(error, product(direction, change));
      for (std::size_t v = 0; v < count; ++v)
      {
         position[v] += length * direction[v];
         residual[v] -= length * change[v];
      }
      const Values next = scaled(residual);
      const glm::dvec2 remaining = product(residual, next);
      const glm::dvec2 keep = ratio(remaining, error);
      for (std::size_t v = 0; v < count; ++v)
      {
         direction[v] = next[v] + keep * direction[v];
      }
      error = remaining;
   }

   return {position.begin(), position.end()};
}
}  // namespace seamproto
