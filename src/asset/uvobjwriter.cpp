#include "asset/uvobjwriter.h"

bool writeUvObj(std::ostream& out, const UvMesh& mesh, const std::string& name, const std::string& material)
{
   return writeUvObjObjects(out, mesh, {{name.empty() ? std::string("asset") : name, 0, mesh.indices.size() / 3}}, material);
}

bool writeUvObjObjects(std::ostream& out, const UvMesh& mesh, const std::vector<MeshObject>& objects, const std::string& material)
{
   std::size_t offset = 1;  // OBJ counts vertices from one, across all objects
   for (const auto& object : objects)
   {
      const auto slice = sliceObject(mesh, object);
      out << "o " << object.name << "\n";
      for (const auto vertex : slice.vertices)
      {
         const auto& position = mesh.positions[vertex];
         out << "v " << position.x << " " << position.y << " " << position.z << "\n";
      }
      for (const auto vertex : slice.vertices)
      {
         out << "vt " << mesh.uvs[vertex].x << " " << mesh.uvs[vertex].y << "\n";
      }
      if (!material.empty())
      {
         out << "usemtl " << material << "\n";
      }
      for (size_t i = 0; (i + 2) < slice.indices.size(); i += 3)
      {
         out << "f";
         for (size_t k = 0; k < 3; ++k)
         {
            const auto index = slice.indices[i + k] + offset;
            out << " " << index << "/" << index;
         }
         out << "\n";
      }
      offset += slice.vertices.size();
   }
   return static_cast<bool>(out);
}
