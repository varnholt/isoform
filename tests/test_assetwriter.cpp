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
#include "core/uniquenames.h"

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
   const std::vector<AssetObject> objects{{"ball \"one\"", *mesh}};
   CHECK(writeGlb(path, objects, maps, "ball \"one\"", error));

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

// Two objects unwrapped into one texture come apart again: each keeps its own faces and name, and nothing is lost.
TEST_CASE(objectsSharingATextureAreWrittenAsSeparateMeshes)
{
   const auto one = ball();
   auto joined = one;
   const auto offset = static_cast<uint32_t>(one.positions.size());
   for (const auto& position : one.positions)
   {
      joined.positions.push_back(position + glm::vec3(50.f, 0.f, 0.f));
   }
   for (const auto index : one.indices)
   {
      joined.indices.push_back(index + offset);
   }
   std::string error;
   const auto unwrapped = unwrapUvs(joined, UvUnwrapOptions{.resolution = 128}, error);
   CHECK(unwrapped.has_value());
   if (!unwrapped)
   {
      return;
   }
   UniqueNames names;
   const std::vector<JoinedObject> places{{names.take("Ball"), offset}, {names.take("Ball"), offset}};
   const auto objects = splitObjects(*unwrapped, places);
   CHECK(objects.size() == 2);
   if (objects.size() != 2)
   {
      return;
   }
   CHECK(objects[0].name == "Ball");
   CHECK(objects[1].name == "Ball 2");
   CHECK(objects[0].mesh.positions.size() + objects[1].mesh.positions.size() == unwrapped->positions.size());
   for (std::size_t i = 0; i < 2; ++i)
   {
      const auto& mesh = objects[i].mesh;
      CHECK(mesh.indices.size() == one.indices.size());
      bool in_place = true;
      for (const auto index : mesh.indices)
      {
         in_place = in_place && (index < mesh.positions.size()) && ((mesh.positions[index].x > 25.f) == (i == 1));
      }
      CHECK(in_place);
   }
}
