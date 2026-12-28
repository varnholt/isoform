#include <glm/gtc/constants.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <vector>

#include "asset/assetwriter.h"
#include "check.h"

namespace
{
/// a closed latitude/longitude sphere of radius 10 mm
Mesh ball()
{
   constexpr int rings = 8;
   constexpr int segments = 12;
   Mesh mesh;
   mesh.positions.emplace_back(0.f, 0.f, 10.f);
   for (int r = 1; r < rings; ++r)
   {
      const auto theta = glm::pi<float>() * static_cast<float>(r) / static_cast<float>(rings);
      for (int s = 0; s < segments; ++s)
      {
         const auto phi = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(segments);
         mesh.positions.emplace_back(
            10.f * std::sin(theta) * std::cos(phi), 10.f * std::sin(theta) * std::sin(phi), 10.f * std::cos(theta)
         );
      }
   }
   mesh.positions.emplace_back(0.f, 0.f, -10.f);
   const auto bottom = static_cast<uint32_t>(mesh.positions.size() - 1);
   auto at = [](int ring, int s) { return static_cast<uint32_t>(1 + (ring - 1) * segments + (s % segments)); };
   for (int s = 0; s < segments; ++s)
   {
      mesh.indices.insert(mesh.indices.end(), {0u, at(1, s), at(1, s + 1)});
      for (int r = 1; r + 1 < rings; ++r)
      {
         mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r + 1, s), at(r + 1, s + 1)});
         mesh.indices.insert(mesh.indices.end(), {at(r, s), at(r + 1, s + 1), at(r, s + 1)});
      }
      mesh.indices.insert(mesh.indices.end(), {at(rings - 1, s), bottom, at(rings - 1, s + 1)});
   }
   return mesh;
}

BakedImage grey(int size)
{
   return BakedImage{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size * 4, 128)};
}

std::uint32_t wordAt(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
   std::uint32_t value = 0;
   std::memcpy(&value, bytes.data() + offset, 4);
   return value;
}
}  // namespace

// A game engine or Blender must be able to open the .glb: a valid container, every accessor inside the buffer,
// every index pointing at a vertex, and the three maps as PNG images.
TEST_CASE(glbOfABallIsAValidGltfFile)
{
   std::string error;
   const auto mesh = unwrapUvs(ball(), UvUnwrapOptions{.resolution = 128}, error);
   CHECK(mesh.has_value());
   if (!mesh)
   {
      return;
   }
   const BakedMaps maps{grey(128), grey(128), grey(128), grey(128), 0};
   const auto path = std::filesystem::temp_directory_path() / "isoform_test_ball.glb";
   CHECK(writeGlb(path, *mesh, maps, "ball \"one\"", error));

   std::ifstream file(path, std::ios::binary);
   const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
   file.close();
   std::filesystem::remove(path);
   CHECK(bytes.size() > 28);
   if (bytes.size() <= 28)
   {
      return;
   }
   CHECK(wordAt(bytes, 0) == 0x46546C67u);  // "glTF"
   CHECK(wordAt(bytes, 4) == 2u);
   CHECK(wordAt(bytes, 8) == bytes.size());
   const auto json_length = wordAt(bytes, 12);
   CHECK(wordAt(bytes, 16) == 0x4E4F534Au);  // "JSON"
   const auto document = nlohmann::json::parse(bytes.begin() + 20, bytes.begin() + 20 + json_length, nullptr, false);
   CHECK(!document.is_discarded());
   if (document.is_discarded())
   {
      return;
   }
   const auto bin_offset = 20 + json_length;
   const auto bin_length = wordAt(bytes, bin_offset);
   CHECK(wordAt(bytes, bin_offset + 4) == 0x004E4942u);  // "BIN\0"
   CHECK(bin_offset + 8 + bin_length == bytes.size());
   CHECK(document["buffers"][0]["byteLength"].get<std::size_t>() == bin_length);
   CHECK(document["meshes"][0]["name"].get<std::string>() == "ball \"one\"");

   for (const auto& view : document["bufferViews"])
   {
      CHECK(view.value("byteOffset", std::size_t{0}) + view["byteLength"].get<std::size_t>() <= bin_length);
   }
   const std::size_t vertex_count = mesh->positions.size();
   for (std::size_t i = 0; i < 4; ++i)
   {
      CHECK(document["accessors"][i]["count"].get<std::size_t>() == vertex_count);
   }
   const auto& index_accessor = document["accessors"][4];
   CHECK(index_accessor["count"].get<std::size_t>() == mesh->indices.size());
   const auto& index_view = document["bufferViews"][index_accessor["bufferView"].get<std::size_t>()];
   const auto index_start = bin_offset + 8 + index_view.value("byteOffset", std::size_t{0});
   bool indices_in_range = true;
   for (std::size_t i = 0; i < mesh->indices.size(); ++i)
   {
      indices_in_range = indices_in_range && (wordAt(bytes, index_start + 4 * i) < vertex_count);
   }
   CHECK(indices_in_range);

   CHECK(document["images"].size() == 3);
   for (const auto& image : document["images"])
   {
      const auto& view = document["bufferViews"][image["bufferView"].get<std::size_t>()];
      const auto start = bin_offset + 8 + view.value("byteOffset", std::size_t{0});
      CHECK(bytes[start] == 0x89 && bytes[start + 1] == 'P' && bytes[start + 2] == 'N' && bytes[start + 3] == 'G');
   }
}

// A game asset holds one mesh per object, named like it, so an engine can move or hide a button on its own.
TEST_CASE(glbHasOneNamedMeshPerObject)
{
   std::string error;
   const auto mesh = unwrapUvs(ball(), UvUnwrapOptions{.resolution = 128}, error);
   CHECK(mesh.has_value());
   if (!mesh)
   {
      return;
   }
   const auto triangles = mesh->indices.size() / 3;
   const std::vector<MeshObject> objects{{"Case", 0, triangles / 2}, {"A button", triangles / 2, triangles - triangles / 2}};
   const BakedMaps maps{grey(128), grey(128), grey(128), grey(128), 0};
   const auto path = std::filesystem::temp_directory_path() / "isoform_test_objects.glb";
   CHECK(writeGlb(path, *mesh, objects, maps, "Game Boy", error));
   std::ifstream file(path, std::ios::binary);
   const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
   file.close();
   std::filesystem::remove(path);
   CHECK(bytes.size() > 28);
   if (bytes.size() <= 28)
   {
      return;
   }
   const auto document = nlohmann::json::parse(bytes.begin() + 20, bytes.begin() + 20 + wordAt(bytes, 12), nullptr, false);
   CHECK(!document.is_discarded() && (document["meshes"].size() == 2));
   if (document.is_discarded() || (document["nodes"].size() != 3))
   {
      CHECK(false);
      return;
   }
   CHECK(document["nodes"][0]["name"] == "Case");
   CHECK(document["nodes"][1]["name"] == "A button");
   CHECK(document["nodes"][2]["name"] == "Game Boy");
   CHECK(document["nodes"][2]["children"].size() == 2);
   std::size_t indices = 0;
   for (const auto& part : document["meshes"])
   {
      indices += document["accessors"][part["primitives"][0]["indices"].get<int>()]["count"].get<std::size_t>();
   }
   CHECK(indices == mesh->indices.size());
}
