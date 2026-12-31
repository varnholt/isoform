#include "core/seamretopology.h"

#include "core/seamlayout.h"

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace
{
double areaOf(const Mesh& mesh)
{
   double area = 0;
   for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
   {
      const auto& a = mesh.positions[mesh.indices[i]];
      const auto& b = mesh.positions[mesh.indices[i + 1]];
      const auto& c = mesh.positions[mesh.indices[i + 2]];
      area += 0.5 * static_cast<double>(glm::length(glm::cross(b - a, c - a)));
   }
   return area;
}

seamproto::PartSurface onePart(const Mesh& mesh)
{
   seamproto::PartSurface surface;
   surface.positions = mesh.positions;
   for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
   {
      surface.triangles.push_back({mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
   }
   surface.triangleParts.assign(surface.triangles.size(), 0);
   return surface;
}

bool hasFold(const PolygonMesh& mesh)
{
   for (const auto& face : mesh.faces)
   {
      const auto corner = [&](int i) { return mesh.positions[face.corners[i % 4]]; };
      const glm::vec3 normal = glm::cross(corner(2) - corner(0), corner(3) - corner(1));
      for (int i = 0; i < 4; ++i)
      {
         if (!(glm::dot(glm::cross(corner(i + 1) - corner(i), corner(i + 3) - corner(i)), normal) > 0.0f))
         {
            return true;
         }
      }
   }
   return false;
}

bool isClosed(const PolygonMesh& mesh)
{
   std::map<std::pair<uint32_t, uint32_t>, int> balance;
   std::map<std::pair<uint32_t, uint32_t>, int> uses;
   for (const auto& face : mesh.faces)
   {
      for (int i = 0; i < 4; ++i)
      {
         const uint32_t from = face.corners[i];
         const uint32_t to = face.corners[(i + 1) % 4];
         const std::pair edge{std::min(from, to), std::max(from, to)};
         balance[edge] += from < to ? 1 : -1;
         ++uses[edge];
      }
   }
   return std::ranges::all_of(balance, [](const auto& edge) { return edge.second == 0; }) &&
          std::ranges::all_of(uses, [](const auto& edge) { return edge.second == 2; });
}
}  // namespace

std::expected<PolygonMesh, std::string> seamRetopology(const Mesh& surface, const QuadRemeshSettings& settings)
{
   constexpr int attempts = 4;
   constexpr double coarser = 1.1;  // counts are rounded per seam, so the first size may miss the budget a little
   constexpr double trianglesPerQuad = 2;

   const auto part = onePart(surface);
   double edge = std::sqrt(trianglesPerQuad * areaOf(surface) / static_cast<double>(std::max<std::size_t>(settings.budget, 1)));
   for (int attempt = 0; attempt < attempts; ++attempt, edge *= coarser)
   {
      auto layout = seamproto::layOutParts(part, glm::radians(settings.crease), static_cast<float>(edge));
      if (!layout)
      {
         return std::unexpected(layout.error());
      }
      if (layout->mesh.runtimeTriangles() > settings.budget)
      {
         continue;
      }
      if (hasFold(layout->mesh))
      {
         return std::unexpected("the layout has folded quads");
      }
      if (!isClosed(layout->mesh))
      {
         return std::unexpected("the layout is not closed");
      }
      return std::move(layout->mesh);
   }
   return std::unexpected("the layout needs more quads than the budget allows");
}

FaceQuality faceQuality(const PolygonMesh& mesh)
{
   constexpr double regularEdges = 4;

   FaceQuality quality;
   std::vector<double> errors;
   std::map<std::pair<uint32_t, uint32_t>, int> edges;
   double areaSum = 0;
   for (const auto& face : mesh.faces)
   {
      const int count = face.cornerCount();
      const auto corner = [&](int i) { return mesh.positions[face.corners[i % count]]; };
      const glm::vec3 across =
         count == 4 ? glm::cross(corner(2) - corner(0), corner(3) - corner(1)) : glm::cross(corner(1) - corner(0), corner(2) - corner(0));
      const double area = 0.5 * static_cast<double>(glm::length(across));
      areaSum += area;
      for (int i = 0; i < count; ++i)
      {
         const glm::vec3 next = corner(i + 1) - corner(i);
         const glm::vec3 previous = corner(i + count - 1) - corner(i);
         const float angle = std::atan2(glm::length(glm::cross(next, previous)), glm::dot(next, previous));
         errors.push_back(std::abs(static_cast<double>(glm::degrees(angle)) - 90.0));
         quality.cornerError += errors.back() * area / count;
         const auto [from, to] = std::minmax(face.corners[i], face.corners[(i + 1) % count]);
         ++edges[{from, to}];
      }
   }
   if (errors.empty())
   {
      return quality;
   }
   quality.cornerError /= std::max(areaSum, 1.0e-30);
   const auto at = errors.begin() + static_cast<std::ptrdiff_t>((errors.size() - 1) * 95 / 100);
   std::nth_element(errors.begin(), at, errors.end());
   quality.badCornerError = *at;

   std::map<uint32_t, int> edgesAt;
   for (const auto& [edge, uses] : edges)
   {
      ++edgesAt[edge.first];
      ++edgesAt[edge.second];
   }
   const auto poles = std::ranges::count_if(edgesAt, [](const auto& vertex) { return vertex.second != regularEdges; });
   quality.poleShare = static_cast<double>(poles) / static_cast<double>(edgesAt.size());
   return quality;
}
