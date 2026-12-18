#include "core/stlwriter.h"

#include <array>
#include <cstring>
#include <fstream>
#include <glm/geometric.hpp>

namespace
{
constexpr auto header_size = 80u;
constexpr auto vertices_per_triangle = 3u;
constexpr auto triangle_record_size = 50u;
constexpr auto floats_per_record = 12u;
constexpr auto minimum_normal_length = 1e-20f;

/// STL is little-endian; the platforms this runs on are too, so the bytes are copied as they are
template <typename Value>
void put(char*& cursor, Value value)
{
   std::memcpy(cursor, &value, sizeof(value));
   cursor += sizeof(value);
}
}  // namespace

bool writeStl(const std::filesystem::path& path, const Mesh& mesh, std::string& error)
{
   std::ofstream stream(path, std::ios::binary);
   if (!stream)
   {
      error = "cannot write " + path.generic_string();
      return false;
   }

   std::array<char, header_size> header{};
   constexpr std::string_view header_text = "binary STL, units: millimetres";
   std::memcpy(header.data(), header_text.data(), header_text.size());
   stream.write(header.data(), header.size());

   const auto triangle_count = static_cast<uint32_t>(mesh.triangleCount());
   stream.write(reinterpret_cast<const char*>(&triangle_count), sizeof(triangle_count));

   std::array<char, triangle_record_size> record{};
   for (auto triangle = 0u; triangle < triangle_count; ++triangle)
   {
      const auto& a = mesh.positions[mesh.indices[triangle * vertices_per_triangle]];
      const auto& b = mesh.positions[mesh.indices[(triangle * vertices_per_triangle) + 1]];
      const auto& c = mesh.positions[mesh.indices[(triangle * vertices_per_triangle) + 2]];
      auto normal = glm::cross(b - a, c - a);
      const auto length = glm::length(normal);
      normal = (length > minimum_normal_length) ? (normal / length) : glm::vec3(0.0f);

      const std::array<float, floats_per_record> floats{normal.x, normal.y, normal.z, a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z};
      auto* cursor = record.data();
      for (const auto value : floats)
      {
         put(cursor, value);
      }
      put(cursor, uint16_t{0});
      stream.write(record.data(), record.size());
   }

   if (!stream)
   {
      error = "writing " + path.generic_string() + " failed";
      return false;
   }
   return true;
}
