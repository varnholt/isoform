#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <numbers>

#include "check.h"
#include "core/marchingtetrahedra.h"
#include "core/stlwriter.h"
#include "core/units.h"

namespace
{
constexpr auto volume_tolerance = 0.02;
constexpr auto stl_header_size = 80;
constexpr auto stl_triangle_size = 50u;

DistanceGrid sampleGrid(const glm::vec3& origin, float cell_size, const glm::ivec3& size, const std::function<float(const glm::vec3&)>& sdf)
{
   DistanceGrid grid;
   grid.size = size;
   grid.origin = origin;
   grid.cell_size = cell_size;
   grid.values.reserve(static_cast<std::size_t>(size.x) * size.y * size.z);
   for (auto z = 0; z < size.z; ++z)
   {
      for (auto y = 0; y < size.y; ++y)
      {
         for (auto x = 0; x < size.x; ++x)
         {
            grid.values.push_back(sdf(origin + cell_size * glm::vec3(x, y, z)));
         }
      }
   }
   return grid;
}

double sphereVolume(double radius)
{
   return 4.0 / 3.0 * std::numbers::pi * radius * radius * radius;
}
}  // namespace

TEST_CASE(sphereIsWatertightWithTheRightVolume)
{
   constexpr auto radius = 10.0f;
   const auto grid = sampleGrid(glm::vec3(-12.0f), 0.5f, glm::ivec3(49), [&](const glm::vec3& p) { return glm::length(p) - radius; });
   const auto mesh = polygonize(grid);
   CHECK(mesh.triangleCount() > 0);
   CHECK(mesh.isWatertight());
   const auto expected = sphereVolume(radius);
   CHECK(std::abs(mesh.volume() - expected) < (volume_tolerance * expected));
}

TEST_CASE(sphereCutByTheBorderIsClosed)
{
   const auto grid = sampleGrid(glm::vec3(0.0f), 0.5f, glm::ivec3(30), [](const glm::vec3& p) { return glm::length(p) - 10.0f; });
   const auto mesh = polygonize(grid);
   CHECK(mesh.triangleCount() > 0);
   CHECK(mesh.isWatertight());
   CHECK(mesh.volume() > 0.0);
}

TEST_CASE(torusIsWatertight)
{
   constexpr auto ring = 10.0f;
   constexpr auto tube = 3.0f;
   const auto grid = sampleGrid(
      glm::vec3(-15.0f),
      0.4f,
      glm::ivec3(76),
      [&](const glm::vec3& p) { return glm::length(glm::vec2(glm::length(glm::vec2(p.x, p.y)) - ring, p.z)) - tube; }
   );
   const auto mesh = polygonize(grid);
   CHECK(mesh.isWatertight());
   const auto expected = 2.0 * std::numbers::pi * std::numbers::pi * ring * tube * tube;
   CHECK(std::abs(mesh.volume() - expected) < (volume_tolerance * expected));
}

TEST_CASE(largeGridIsFast)
{
   constexpr auto samples = 256;
   constexpr auto max_seconds = 20.0;
   const auto grid = sampleGrid(glm::vec3(-32.0f), 0.25f, glm::ivec3(samples), [](const glm::vec3& p) { return glm::length(p) - 25.0f; });
   const auto start = std::chrono::steady_clock::now();
   const auto mesh = polygonize(grid);
   const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
   CHECK(elapsed.count() < max_seconds);
   CHECK(mesh.isWatertight());
}

TEST_CASE(stlWritesEveryTriangle)
{
   const auto grid = sampleGrid(glm::vec3(-6.0f), 1.0f, glm::ivec3(13), [](const glm::vec3& p) { return glm::length(p) - 5.0f; });
   const auto mesh = polygonize(grid);
   const auto path = std::filesystem::temp_directory_path() / "meshing_test.stl";
   std::string error;
   CHECK(writeStl(path, mesh, error));

   std::ifstream stream(path, std::ios::binary);
   stream.seekg(stl_header_size);
   uint32_t count = 0;
   stream.read(reinterpret_cast<char*>(&count), sizeof(count));
   CHECK(count == mesh.triangleCount());
   stream.close();
   CHECK(std::filesystem::file_size(path) == (stl_header_size + sizeof(count) + (stl_triangle_size * count)));
   std::filesystem::remove(path);
}

TEST_CASE(unitsConvert)
{
   CHECK(fromDisplay(1.0, DisplayUnit::Inch) == 25.4);
   CHECK(toDisplay(25.0, DisplayUnit::Centimetre) == 2.5);
   CHECK(formatLength(12.5, DisplayUnit::Millimetre) == "12.5 mm");
   CHECK(formatLength(20.0, DisplayUnit::Millimetre) == "20 mm");
   CHECK(formatLength(1500.0, DisplayUnit::Metre) == "1.5 m");
}
