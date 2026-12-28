#include "asset/uvobjwriter.h"

bool writeUvObj(std::ostream& out, const UvMesh& mesh, const std::string& name, const std::string& material, size_t vertices_before)
{
   out << "o " << (name.empty() ? std::string("asset") : name) << "\n";
   for (const auto& position : mesh.positions)
   {
      out << "v " << position.x << " " << position.y << " " << position.z << "\n";
   }
   for (const auto& uv : mesh.uvs)
   {
      out << "vt " << uv.x << " " << uv.y << "\n";
   }
   if (!material.empty())
   {
      out << "usemtl " << material << "\n";
   }
   for (size_t i = 0; (i + 2) < mesh.indices.size(); i += 3)
   {
      out << "f";
      for (size_t k = 0; k < 3; ++k)
      {
         const auto index = vertices_before + mesh.indices[i + k] + 1;
         out << " " << index << "/" << index;
      }
      out << "\n";
   }
   return static_cast<bool>(out);
}
