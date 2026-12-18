#include "core/mesh.h"

#include <glm/geometric.hpp>
#include <unordered_map>

namespace
{
constexpr auto vertices_per_triangle = 3u;
constexpr auto tetrahedron_volume_divisor = 6.0;
constexpr auto index_bits = 32u;

uint64_t edgeKey(uint32_t from, uint32_t to)
{
   return (static_cast<uint64_t>(from) << index_bits) | to;
}
}  // namespace

std::size_t Mesh::triangleCount() const
{
   return indices.size() / vertices_per_triangle;
}

double Mesh::volume() const
{
   // sum of signed tetrahedra from the origin to each triangle; the parts outside the shape cancel out
   auto sum = 0.0;
   for (auto i = 0u; (i + 2) < indices.size(); i += vertices_per_triangle)
   {
      const glm::dvec3 a = positions[indices[i]];
      const glm::dvec3 b = positions[indices[i + 1]];
      const glm::dvec3 c = positions[indices[i + 2]];
      sum += glm::dot(a, glm::cross(b, c));
   }
   return sum / tetrahedron_volume_divisor;
}

bool Mesh::isWatertight() const
{
   if (indices.empty() || ((indices.size() % vertices_per_triangle) != 0))
   {
      return false;
   }

   // every directed edge must appear once, and its reverse once in the neighbouring triangle
   std::unordered_map<uint64_t, int> directed_edges;
   directed_edges.reserve(indices.size());
   for (auto i = 0u; i < indices.size(); i += vertices_per_triangle)
   {
      for (auto corner = 0u; corner < vertices_per_triangle; ++corner)
      {
         const auto from = indices[i + corner];
         const auto to = indices[i + ((corner + 1) % vertices_per_triangle)];
         if (++directed_edges[edgeKey(from, to)] > 1)
         {
            return false;
         }
      }
   }
   for (const auto& [key, count] : directed_edges)
   {
      const auto from = static_cast<uint32_t>(key >> index_bits);
      const auto to = static_cast<uint32_t>(key);
      if (directed_edges.find(edgeKey(to, from)) == directed_edges.end())
      {
         return false;
      }
   }
   return true;
}
