#include "asset/assetwriter.h"

#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>

#include "asset/uvobjwriter.h"
#include "core/parallelfor.h"

namespace
{
constexpr std::uint32_t glb_magic = 0x46546C67;   // "glTF"
constexpr std::uint32_t json_chunk = 0x4E4F534A;  // "JSON"
constexpr std::uint32_t bin_chunk = 0x004E4942;   // "BIN"
constexpr int gl_float = 5126;
constexpr int gl_unsigned_int = 5125;
constexpr int gl_array_buffer = 34962;
constexpr int gl_element_array_buffer = 34963;
constexpr float millimetres_to_metres = 0.001f;

// Isoform's Z up to glTF's Y up
glm::vec3 toGltf(const glm::vec3& v)
{
   return glm::vec3(v.x, v.z, -v.y);
}

std::string escaped(const std::string& text)
{
   std::string out;
   for (const auto c : text)
   {
      if ((c == '"') || (c == '\\'))
      {
         out += '\\';
      }
      if (static_cast<unsigned char>(c) >= 0x20)
      {
         out += c;
      }
   }
   return out;
}

struct BinaryBuilder
{
   std::vector<std::uint8_t> bytes;
   std::ostringstream views;
   int view_count = 0;

   int add(const void* data, std::size_t size, int target)
   {
      while (bytes.size() % 4 != 0)
      {
         bytes.push_back(0);
      }
      const auto offset = bytes.size();
      bytes.resize(offset + size);
      std::memcpy(bytes.data() + offset, data, size);
      views << (view_count ? "," : "") << "{\"buffer\":0,\"byteOffset\":" << offset << ",\"byteLength\":" << size;
      if (target)
      {
         views << ",\"target\":" << target;
      }
      views << "}";
      return view_count++;
   }
};

bool writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes, std::string& error)
{
   std::ofstream file(path, std::ios::binary);
   file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
   file.close();
   if (!file)
   {
      error = "could not write " + path.string();
      return false;
   }
   return true;
}
}  // namespace

bool writeGlb(const std::filesystem::path& path, const UvMesh& mesh, const BakedMaps& maps, const std::string& name, std::string& error)
{
   return writeGlb(path, mesh, {{name, 0, mesh.indices.size() / 3}}, maps, name, error);
}

bool writeGlb(
   const std::filesystem::path& path,
   const UvMesh& mesh,
   const std::vector<MeshObject>& objects,
   const BakedMaps& maps,
   const std::string& name,
   std::string& error
)
{
   const auto normals = vertexNormals(mesh);
   const auto tangents = vertexTangents(mesh, normals);
   BinaryBuilder bin;
   std::ostringstream accessors, meshes, nodes;
   int accessor_count = 0;
   std::size_t written = 0;
   for (const auto& object : objects)
   {
      // each object gets its own vertices, so a game engine imports it as a mesh of its own
      const auto slice = sliceObject(mesh, object);
      if (slice.indices.empty())
      {
         continue;
      }
      const auto count = slice.vertices.size();
      std::vector<glm::vec3> positions(count);
      std::vector<glm::vec3> gl_normals(count);
      std::vector<glm::vec4> gl_tangents(count);
      std::vector<glm::vec2> uvs(count);
      glm::vec3 low(std::numeric_limits<float>::max());
      glm::vec3 high(std::numeric_limits<float>::lowest());
      for (std::size_t i = 0; i < count; ++i)
      {
         const auto v = slice.vertices[i];
         positions[i] = toGltf(mesh.positions[v]) * millimetres_to_metres;
         low = glm::min(low, positions[i]);
         high = glm::max(high, positions[i]);
         gl_normals[i] = toGltf(normals[v]);
         gl_tangents[i] = glm::vec4(toGltf(glm::vec3(tangents[v])), tangents[v].w);
         uvs[i] = glm::vec2(mesh.uvs[v].x, 1.0f - mesh.uvs[v].y);  // glTF's v runs down the image
      }
      const auto position_view = bin.add(positions.data(), count * sizeof(glm::vec3), gl_array_buffer);
      const auto normal_view = bin.add(gl_normals.data(), count * sizeof(glm::vec3), gl_array_buffer);
      const auto tangent_view = bin.add(gl_tangents.data(), count * sizeof(glm::vec4), gl_array_buffer);
      const auto uv_view = bin.add(uvs.data(), count * sizeof(glm::vec2), gl_array_buffer);
      const auto index_view = bin.add(slice.indices.data(), slice.indices.size() * sizeof(std::uint32_t), gl_element_array_buffer);
      const auto first = accessor_count;
      // clang-format off
      accessors << (first ? "," : "")
        << "{\"bufferView\":" << position_view << ",\"componentType\":" << gl_float << ",\"count\":" << count << ",\"type\":\"VEC3\",\"min\":["
        << low.x << "," << low.y << "," << low.z << "],\"max\":[" << high.x << "," << high.y << "," << high.z << "]},"
        << "{\"bufferView\":" << normal_view << ",\"componentType\":" << gl_float << ",\"count\":" << count << ",\"type\":\"VEC3\"},"
        << "{\"bufferView\":" << tangent_view << ",\"componentType\":" << gl_float << ",\"count\":" << count << ",\"type\":\"VEC4\"},"
        << "{\"bufferView\":" << uv_view << ",\"componentType\":" << gl_float << ",\"count\":" << count << ",\"type\":\"VEC2\"},"
        << "{\"bufferView\":" << index_view << ",\"componentType\":" << gl_unsigned_int << ",\"count\":" << slice.indices.size()
        << ",\"type\":\"SCALAR\"}";
      meshes << (written ? "," : "") << "{\"name\":\"" << escaped(object.name) << "\",\"primitives\":[{\"attributes\":{\"POSITION\":"
        << first << ",\"NORMAL\":" << first + 1 << ",\"TANGENT\":" << first + 2 << ",\"TEXCOORD_0\":" << first + 3
        << "},\"indices\":" << first + 4 << ",\"material\":0}]}";
      nodes << (written ? "," : "") << "{\"mesh\":" << written << ",\"name\":\"" << escaped(object.name) << "\"}";
      // clang-format on
      accessor_count += 5;
      ++written;
   }
   if (written == 0)
   {
      error = "the mesh has no triangles";
      return false;
   }
   int image_views[3];
   const BakedImage* images[3] = {&maps.color, &maps.normal, &maps.occlusion};
   // encoding a large map takes seconds; the maps are independent, so they encode side by side
   std::array<std::vector<std::uint8_t>, 3> pngs;
   parallelFor(pngs.size(), [&](std::size_t i) { pngs[i] = encodePng(*images[i]); });
   for (int i = 0; i < 3; ++i)
   {
      image_views[i] = bin.add(pngs[i].data(), pngs[i].size(), 0);
   }
   while (bin.bytes.size() % 4 != 0)
   {
      bin.bytes.push_back(0);
   }

   std::ostringstream j;
   // One JSON document, laid out by hand so the keys line up.
   // clang-format off
   // a single mesh is the scene's one node; several hang below one node named like the part
   const bool single = written == 1;
   j << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Isoform\"},\"scene\":0,\"scenes\":[{\"nodes\":[" << (single ? 0 : written)
     << "]}],\"nodes\":[" << nodes.str();
   if (!single)
   {
      j << ",{\"name\":\"" << escaped(name) << "\",\"children\":[";
      for (std::size_t i = 0; i < written; ++i)
      {
         j << (i ? "," : "") << i;
      }
      j << "]}";
   }
   j << "],\"meshes\":[" << meshes.str() << "],"
     << "\"materials\":[{\"name\":\"" << escaped(name) << "\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0},"
     << "\"metallicRoughnessTexture\":{\"index\":2},\"metallicFactor\":1,\"roughnessFactor\":1},"
     << "\"normalTexture\":{\"index\":1},\"occlusionTexture\":{\"index\":2}}],"
     << "\"textures\":[{\"source\":0,\"sampler\":0},{\"source\":1,\"sampler\":0},{\"source\":2,\"sampler\":0}],"
     << "\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987}],"
     << "\"images\":[";
   for (int i = 0; i < 3; ++i)
   {
      j << (i ? "," : "") << "{\"bufferView\":" << image_views[i] << ",\"mimeType\":\"image/png\"}";
   }
   j << "],\"accessors\":[" << accessors.str() << "],"
     << "\"bufferViews\":[" << bin.views.str() << "],\"buffers\":[{\"byteLength\":" << bin.bytes.size() << "}]}";
   // clang-format on
   auto json = j.str();
   while (json.size() % 4 != 0)
   {
      json += ' ';
   }

   std::vector<std::uint8_t> file;
   auto put = [&file](std::uint32_t value)
   {
      const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
      file.insert(file.end(), bytes, bytes + 4);
   };
   const auto total = 12 + 8 + json.size() + 8 + bin.bytes.size();
   put(glb_magic);
   put(2);
   put(static_cast<std::uint32_t>(total));
   put(static_cast<std::uint32_t>(json.size()));
   put(json_chunk);
   file.insert(file.end(), json.begin(), json.end());
   put(static_cast<std::uint32_t>(bin.bytes.size()));
   put(bin_chunk);
   file.insert(file.end(), bin.bytes.begin(), bin.bytes.end());
   return writeFile(path, file, error);
}

bool writeMapPngs(const std::filesystem::path& path, const BakedMaps& maps, std::string& error)
{
   const auto stem = path.stem().string();
   const std::array<std::pair<const BakedImage*, const char*>, 4> files{
      {{&maps.color, "_color.png"}, {&maps.normal, "_normal.png"}, {&maps.occlusion, "_orm.png"}, {&maps.curvature, "_curvature.png"}}
   };
   std::array<std::vector<std::uint8_t>, files.size()> pngs;
   parallelFor(files.size(), [&](std::size_t i) { pngs[i] = encodePng(*files[i].first); });
   for (std::size_t i = 0; i < files.size(); ++i)
   {
      if (!writeFile(path.parent_path() / (stem + files[i].second), pngs[i], error))
      {
         return false;
      }
   }
   return true;
}

bool writeCurvaturePng(const std::filesystem::path& path, const BakedMaps& maps, std::string& error)
{
   return writeFile(path.parent_path() / (path.stem().string() + "_curvature.png"), encodePng(maps.curvature), error);
}

bool writeObjWithMaps(
   const std::filesystem::path& path,
   const UvMesh& mesh,
   const BakedMaps& maps,
   const std::string& name,
   std::string& error
)
{
   return writeObjWithMaps(path, mesh, {{name.empty() ? std::string("asset") : name, 0, mesh.indices.size() / 3}}, maps, error);
}

bool writeObjWithMaps(
   const std::filesystem::path& path,
   const UvMesh& mesh,
   const std::vector<MeshObject>& objects,
   const BakedMaps& maps,
   std::string& error
)
{
   if (!writeMapPngs(path, maps, error))
   {
      return false;
   }
   const auto stem = path.stem().string();
   const auto mtl_path = std::filesystem::path(path).replace_extension(".mtl");
   std::ofstream mtl(mtl_path);
   mtl << "newmtl " << stem << "\nKd 1 1 1\nKa 0 0 0\nKs 0 0 0\n"
       << "map_Kd " << stem << "_color.png\n"
       << "norm " << stem << "_normal.png\nmap_Bump " << stem << "_normal.png\n"
       << "map_Ka " << stem << "_orm.png\n"
       << "map_Pr -imfchan g " << stem << "_orm.png\nmap_Pm -imfchan b " << stem << "_orm.png\n";
   mtl.close();
   std::ofstream obj(path);
   obj << "mtllib " << mtl_path.filename().string() << "\n";
   if (!mtl || !writeUvObjObjects(obj, mesh, objects, stem) || !(obj.close(), obj))
   {
      error = "could not write " + path.string();
      return false;
   }
   return true;
}
