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

constexpr std::size_t accessors_per_mesh = 5;  // position, normal, tangent, texture coordinate, index

// adds the mesh's vertex data to the buffer and describes it in \p accessors_per_mesh accessors
void addMesh(const UvMesh& mesh, BinaryBuilder& bin, std::ostringstream& accessors)
{
   const auto normals = vertexNormals(mesh);
   const auto tangents = vertexTangents(mesh, normals);
   const auto count = mesh.positions.size();
   std::vector<glm::vec3> positions(count);
   std::vector<glm::vec3> gl_normals(count);
   std::vector<glm::vec4> gl_tangents(count);
   std::vector<glm::vec2> uvs(count);
   glm::vec3 low(std::numeric_limits<float>::max());
   glm::vec3 high(std::numeric_limits<float>::lowest());
   for (std::size_t i = 0; i < count; ++i)
   {
      positions[i] = toGltf(mesh.positions[i]) * millimetres_to_metres;
      low = glm::min(low, positions[i]);
      high = glm::max(high, positions[i]);
      gl_normals[i] = toGltf(normals[i]);
      gl_tangents[i] = glm::vec4(toGltf(glm::vec3(tangents[i])), tangents[i].w);
      uvs[i] = glm::vec2(mesh.uvs[i].x, 1.0f - mesh.uvs[i].y);  // glTF's v runs down the image
   }
   const auto position_view = bin.add(positions.data(), count * sizeof(glm::vec3), gl_array_buffer);
   const auto normal_view = bin.add(gl_normals.data(), count * sizeof(glm::vec3), gl_array_buffer);
   const auto tangent_view = bin.add(gl_tangents.data(), count * sizeof(glm::vec4), gl_array_buffer);
   const auto uv_view = bin.add(uvs.data(), count * sizeof(glm::vec2), gl_array_buffer);
   const auto index_view = bin.add(mesh.indices.data(), mesh.indices.size() * sizeof(std::uint32_t), gl_element_array_buffer);
   const auto describe = [&accessors](int view, int component, std::size_t elements, const char* type) -> std::ostringstream&
   {
      accessors << "{\"bufferView\":" << view << ",\"componentType\":" << component << ",\"count\":" << elements << ",\"type\":\"" << type
                << "\"";
      return accessors;
   };
   describe(position_view, gl_float, count, "VEC3")
      << ",\"min\":[" << low.x << "," << low.y << "," << low.z << "],\"max\":[" << high.x << "," << high.y << "," << high.z << "]},";
   describe(normal_view, gl_float, count, "VEC3") << "},";
   describe(tangent_view, gl_float, count, "VEC4") << "},";
   describe(uv_view, gl_float, count, "VEC2") << "},";
   describe(index_view, gl_unsigned_int, mesh.indices.size(), "SCALAR") << "}";
}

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

std::vector<AssetObject> splitObjects(const UvMesh& mesh, std::span<const JoinedObject> joined)
{
   std::vector<AssetObject> objects;
   std::vector<std::uint32_t> object_of_source;
   for (const auto& object : joined)
   {
      object_of_source.insert(object_of_source.end(), object.vertex_count, static_cast<std::uint32_t>(objects.size()));
      objects.push_back({object.name, {}});
   }
   std::vector<std::uint32_t> local(mesh.positions.size());
   for (std::size_t v = 0; v < mesh.positions.size(); ++v)
   {
      auto& target = objects[object_of_source.at(mesh.source_index[v])].mesh;
      local[v] = static_cast<std::uint32_t>(target.positions.size());
      target.positions.push_back(mesh.positions[v]);
      target.uvs.push_back(mesh.uvs[v]);
      target.source_index.push_back(mesh.source_index[v]);
   }
   for (std::size_t t = 0; t < mesh.chart.size(); ++t)
   {
      auto& target = objects[object_of_source.at(mesh.source_index[mesh.indices[3 * t]])].mesh;
      for (std::size_t corner = 0; corner < 3; ++corner)
      {
         target.indices.push_back(local[mesh.indices[3 * t + corner]]);
      }
      target.chart.push_back(mesh.chart[t]);
   }
   std::erase_if(objects, [](const AssetObject& object) { return object.mesh.indices.empty(); });
   for (auto& object : objects)
   {
      object.mesh.chart_count = mesh.chart_count;
   }
   return objects;
}

bool writeGlb(
   const std::filesystem::path& path,
   std::span<const AssetObject> objects,
   const BakedMaps& maps,
   const std::string& name,
   std::string& error
)
{
   BinaryBuilder bin;
   std::ostringstream nodes;
   std::ostringstream node_indices;
   std::ostringstream meshes;
   std::ostringstream accessors;
   for (std::size_t i = 0; i < objects.size(); ++i)
   {
      const auto* separator = (i > 0) ? "," : "";
      const auto object_name = escaped(objects[i].name);
      node_indices << separator << i;
      nodes << separator << "{\"mesh\":" << i << ",\"name\":\"" << object_name << "\"}";
      const auto first = accessors_per_mesh * i;
      meshes << separator << "{\"name\":\"" << object_name << "\",\"primitives\":[{\"attributes\":{\"POSITION\":" << first
             << ",\"NORMAL\":" << first + 1 << ",\"TANGENT\":" << first + 2 << ",\"TEXCOORD_0\":" << first + 3
             << "},\"indices\":" << first + 4 << ",\"material\":0}]}";
      accessors << separator;
      addMesh(objects[i].mesh, bin, accessors);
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
   j << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Isoform\"},\"scene\":0,\"scenes\":[{\"nodes\":[" << node_indices.str() << "]}],"
     << "\"nodes\":[" << nodes.str() << "],\"meshes\":[" << meshes.str() << "],"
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

bool writeObjWithMaps(const std::filesystem::path& path, std::span<const AssetObject> objects, const BakedMaps& maps, std::string& error)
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
   bool written = static_cast<bool>(mtl);
   std::size_t vertices = 0;
   for (const auto& object : objects)
   {
      written = written && writeUvObj(obj, object.mesh, object.name, stem, vertices);
      vertices += object.mesh.positions.size();
   }
   obj.close();
   if (!written || !obj)
   {
      error = "could not write " + path.string();
      return false;
   }
   return true;
}
