#include <algorithm>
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
#include "core/printlayout.h"
#include "core/samplingregion.h"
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

TEST_CASE(printLayoutKeepsCutsAndLeavesTheOriginalAlone)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   const auto& add = *library.find("union");
   const auto& box = *library.find("box");
   scene.insert(scene.makeLight(LightType::Point), 0, 0);
   const int body = scene.insert(scene.makeShape(box, add), 0, 1);
   const int hole = scene.insert(scene.makeShape(box, *library.find("subtract")), 0, 2);
   const int group = scene.insert(scene.makeGroup("Kit", add), 0, 3);
   const int piece = scene.insert(scene.makeShape(box, add), group, 0);
   const int hidden = scene.insert(scene.makeShape(box, add), 0, 4);
   scene.find(hidden)->visible = false;
   auto sources = printing::sources(scene, library);
   CHECK(sources.size() == 2);
   if (sources.size() != 2)
   {
      return;
   }
   CHECK(sources[0].find(body) && sources[0].find(hole) && !sources[0].find(piece));
   CHECK(sources[1].find(piece) && !sources[1].find(hole) && !sources[1].find(hidden));
   sources[0].find(body)->transform.position.x = 12;
   CHECK(scene.find(body)->transform.position.x == 0);
}

TEST_CASE(printPlatesOrientSeparateAndExportWatertightParts)
{
   const auto grid = sampleGrid(
      glm::vec3(-6),
      0.25f,
      glm::ivec3(49),
      [](const glm::vec3& p) { return std::max({std::abs(p.x) - 0.3f, std::abs(p.y) - 3.0f, std::abs(p.z) - 4.5f}); }
   );
   printing::Settings settings;
   settings.bed = {9.5f, 15.5f};
   settings.nozzle = 0.7f;
   const auto part = printing::prepare("Panel", grid, settings);
   CHECK(part.error.empty());
   CHECK(part.mesh.isWatertight());
   CHECK(std::abs(part.size.z - 0.6f) < 0.001f);
   CHECK(part.warnings.size() >= 2);
   std::vector<printing::Part> parts(3, part);
   CHECK(printing::arrange(parts, settings.bed) == 2);
   CHECK(parts[0].plate == 0 && parts[1].plate == 0 && parts[2].plate == 1);
   CHECK(parts[1].offset.y >= parts[0].size.y + 3);
   for (const auto& item : parts)
   {
      CHECK(item.offset.x + item.size.x <= settings.bed.x);
      CHECK(item.offset.y + item.size.y <= settings.bed.y);
      CHECK(item.mesh.volume() > 0);
      for (const auto& p : item.mesh.positions)
      {
         CHECK(p.z >= 0);
      }
   }
   const auto directory = std::filesystem::temp_directory_path() /
                          ("isoform-print-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   std::string error;
   const bool written = printing::exportParts(directory, parts, error);
   CHECK(written);
   if (written)
   {
      CHECK(!printing::exportParts(directory, parts, error));
      for (const auto* name : {"plate-1-part-1.stl", "plate-1-part-2.stl", "plate-2-part-3.stl"})
      {
         CHECK(std::filesystem::file_size(directory / name) == 84 + 50 * part.mesh.triangleCount());
         std::filesystem::remove(directory / name);
      }
      std::filesystem::remove(directory);
   }
   settings.bed = glm::vec2(4);
   CHECK(!printing::prepare("Oversize", grid, settings).error.empty());
   auto clipped = grid;
   clipped.values.front() = -1;
   CHECK(!printing::prepare("Clipped", clipped, settings).error.empty());
}

TEST_CASE(unitsConvert)
{
   CHECK(fromDisplay(1.0, DisplayUnit::Inch) == 25.4);
   CHECK(toDisplay(25.0, DisplayUnit::Centimetre) == 2.5);
   CHECK(formatLength(12.5, DisplayUnit::Millimetre) == "12.5 mm");
   CHECK(formatLength(20.0, DisplayUnit::Millimetre) == "20 mm");
   CHECK(formatLength(1500.0, DisplayUnit::Metre) == "1.5 m");
}

TEST_CASE(bigModelGetsTheFinestCellsThatFitTheSampleLimit)
{
   // about the size of the Game Boy example, open
   const Bounds big{{-41.0f, -40.0f, -23.0f}, {41.0f, 40.0f, 107.0f}};
   constexpr double limit = 8.0e6;
   const auto grid = gridWithinSamples(big, 0.5f, limit);
   CHECK(sampleCount(grid) <= limit);
   CHECK(sampleCount(gridAround(big, grid.cell_size * 0.97f)) > limit);

   const Bounds small{glm::vec3(-5.0f), glm::vec3(5.0f)};
   CHECK(gridWithinSamples(small, 0.5f, limit).cell_size == 0.5f);
}
