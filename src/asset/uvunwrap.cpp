#include "asset/uvunwrap.h"

#include <xatlas.h>

#include <algorithm>
#include <cstdint>
#include <memory>

std::optional<UvMesh> unwrapUvs(const Mesh& mesh, const UvUnwrapOptions& options, std::string& error)
{
   if (mesh.indices.empty() || mesh.positions.empty())
   {
      error = "the mesh has no triangles";
      return std::nullopt;
   }

   std::unique_ptr<xatlas::Atlas, void (*)(xatlas::Atlas*)> atlas(xatlas::Create(), xatlas::Destroy);
   xatlas::MeshDecl declaration;
   declaration.vertexPositionData = mesh.positions.data();
   declaration.vertexCount = static_cast<uint32_t>(mesh.positions.size());
   declaration.vertexPositionStride = sizeof(glm::vec3);
   declaration.indexData = mesh.indices.data();
   declaration.indexCount = static_cast<uint32_t>(mesh.indices.size());
   declaration.indexFormat = xatlas::IndexFormat::UInt32;
   if (const auto added = xatlas::AddMesh(atlas.get(), declaration); added != xatlas::AddMeshError::Success)
   {
      error = std::string("UV unwrap: ") + xatlas::StringForEnum(added);
      return std::nullopt;
   }

   xatlas::PackOptions pack;
   pack.resolution = static_cast<uint32_t>(options.resolution);
   pack.padding = static_cast<uint32_t>(options.padding);
   pack.bilinear = true;
   pack.blockAlign = true;
   xatlas::Generate(atlas.get(), xatlas::ChartOptions{}, pack);
   if ((atlas->meshCount != 1) || (atlas->width == 0) || (atlas->height == 0))
   {
      error = "UV unwrap produced no atlas";
      return std::nullopt;
   }

   const auto& output = atlas->meshes[0];
   const glm::vec2 size(static_cast<float>(atlas->width), static_cast<float>(atlas->height));
   UvMesh result;
   result.chart_count = atlas->chartCount;
   result.positions.reserve(output.vertexCount);
   result.uvs.reserve(output.vertexCount);
   result.source_index.reserve(output.vertexCount);
   for (uint32_t i = 0; i < output.vertexCount; ++i)
   {
      const auto& vertex = output.vertexArray[i];
      result.positions.push_back(mesh.positions[vertex.xref]);
      result.uvs.emplace_back(glm::vec2(vertex.uv[0], vertex.uv[1]) / size);
      result.source_index.push_back(vertex.xref);
   }
   result.indices.assign(output.indexArray, output.indexArray + output.indexCount);
   result.chart.assign(output.indexCount / 3, 0);
   for (uint32_t c = 0; c < output.chartCount; ++c)
   {
      const auto& chart = output.chartArray[c];
      for (uint32_t f = 0; f < chart.faceCount; ++f)
      {
         result.chart[chart.faceArray[f]] = c;
      }
   }
   return result;
}

MeshObjectSlice sliceObject(const UvMesh& mesh, const MeshObject& object)
{
   MeshObjectSlice slice;
   std::vector<uint32_t> local(mesh.positions.size(), UINT32_MAX);
   const auto end = std::min(3 * (object.first_triangle + object.triangles), mesh.indices.size());
   for (auto i = 3 * object.first_triangle; i < end; ++i)
   {
      auto& index = local[mesh.indices[i]];
      if (index == UINT32_MAX)
      {
         index = static_cast<uint32_t>(slice.vertices.size());
         slice.vertices.push_back(mesh.indices[i]);
      }
      slice.indices.push_back(index);
   }
   return slice;
}
