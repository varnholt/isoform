#include "gpu/checks/checkcommon.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec4.hpp>

#include "gpu/gl.h"

namespace gpucheck
{
namespace
{
constexpr int bmp_header_size = 54;
constexpr int bmp_info_size = 40;
constexpr int bmp_bits_per_pixel = 24;
constexpr int bmp_row_alignment = 4;

void putLittleEndian(std::vector<unsigned char>& bytes, std::size_t offset, unsigned int value, int size)
{
   for (int i = 0; i < size; i++)
   {
      bytes[offset + static_cast<std::size_t>(i)] = static_cast<unsigned char>((value >> (8 * i)) & 0xFF);
   }
}
}  // namespace

bool writeBmp(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& rgba)
{
   const auto row_size = ((width * 3) + bmp_row_alignment - 1) / bmp_row_alignment * bmp_row_alignment;
   const auto image_size = row_size * height;
   std::vector<unsigned char> bytes(static_cast<std::size_t>(bmp_header_size + image_size), 0);
   bytes[0] = 'B';
   bytes[1] = 'M';
   putLittleEndian(bytes, 2, static_cast<unsigned int>(bytes.size()), 4);
   putLittleEndian(bytes, 10, bmp_header_size, 4);
   putLittleEndian(bytes, 14, bmp_info_size, 4);
   putLittleEndian(bytes, 18, static_cast<unsigned int>(width), 4);
   putLittleEndian(bytes, 22, static_cast<unsigned int>(height), 4);
   putLittleEndian(bytes, 26, 1, 2);
   putLittleEndian(bytes, 28, bmp_bits_per_pixel, 2);
   putLittleEndian(bytes, 34, static_cast<unsigned int>(image_size), 4);
   for (int y = 0; y < height; y++)
   {
      for (int x = 0; x < width; x++)
      {
         const auto source = static_cast<std::size_t>((y * width + x) * rgba_channels);
         const auto target = static_cast<std::size_t>(bmp_header_size + y * row_size + x * 3);
         bytes[target + 0] = rgba[source + 2];
         bytes[target + 1] = rgba[source + 1];
         bytes[target + 2] = rgba[source + 0];
      }
   }
   std::ofstream file(path, std::ios::binary);
   file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
   return file.good();
}

std::vector<unsigned char> readTexture(unsigned int texture, int width, int height)
{
   std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * rgba_channels));
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
   return pixels;
}

const NodeType& requireType(const NodeLibrary& library, const char* id)
{
   const auto* type = library.find(id);
   if (type == nullptr)
   {
      std::fprintf(stderr, "node type '%s' is missing from the library\n", id);
      std::exit(EXIT_FAILURE);
   }
   return *type;
}

void setValue(NodeInstance& instance, const NodeType& type, const char* name, const glm::vec3& value)
{
   const auto index = type.parameterIndex(name);
   if (index < 0)
   {
      std::fprintf(stderr, "node type '%s' has no parameter '%s'\n", type.id.c_str(), name);
      std::exit(EXIT_FAILURE);
   }
   instance.values[static_cast<std::size_t>(index)] = value;
}

TestScene buildScene(const NodeLibrary& library)
{
   const auto& union_type = requireType(library, "union");
   const auto& subtract_smooth = requireType(library, "subtract_smooth");
   const auto& box_type = requireType(library, "chamfer_box");
   const auto& cylinder_type = requireType(library, "cylinder");
   const auto& sphere_type = requireType(library, "sphere");
   const auto& twist_type = requireType(library, "twist");

   TestScene test;
   auto group = test.scene.makeGroup("Twisted", union_type);
   auto twist = NodeInstance::fromType(twist_type);
   setValue(twist, twist_type, "angle", glm::vec3(twist_angle_degrees, 0.0f, 0.0f));
   setValue(twist, twist_type, "height", glm::vec3(twist_height_mm, 0.0f, 0.0f));
   group.modifiers.push_back(twist);
   test.group_id = test.scene.insert(group, 0, 0);

   auto box = test.scene.makeShape(box_type, union_type);
   setValue(box.shape, box_type, "width", glm::vec3(40.0f, 0.0f, 0.0f));
   setValue(box.shape, box_type, "box_length", glm::vec3(40.0f, 0.0f, 0.0f));
   setValue(box.shape, box_type, "height", glm::vec3(24.0f, 0.0f, 0.0f));
   setValue(box.shape, box_type, "fillet", glm::vec3(3.0f, 0.0f, 0.0f));
   box.transform.position = glm::vec3(0.0f, 0.0f, 0.0f);
   box.material = {basicMaterial(library, glm::vec3(0.55f, 0.62f, 0.75f), 0.45f, 0.0f)};
   test.box_id = test.scene.insert(box, test.group_id, 0);

   auto cylinder = test.scene.makeShape(cylinder_type, subtract_smooth);
   setValue(cylinder.shape, cylinder_type, "radius", glm::vec3(9.0f, 0.0f, 0.0f));
   setValue(cylinder.shape, cylinder_type, "height", glm::vec3(40.0f, 0.0f, 0.0f));
   setValue(cylinder.operation, subtract_smooth, "radius", glm::vec3(2.0f, 0.0f, 0.0f));
   cylinder.transform.position = glm::vec3(0.0f, 0.0f, -8.0f);
   test.cylinder_id = test.scene.insert(cylinder, test.group_id, 1);

   auto sphere = test.scene.makeShape(sphere_type, union_type);
   setValue(sphere.shape, sphere_type, "radius", glm::vec3(11.0f, 0.0f, 0.0f));
   sphere.transform.position = sphere_center;
   sphere.material = {basicMaterial(library, glm::vec3(0.85f, 0.45f, 0.3f), 0.45f, 0.0f)};
   test.sphere_id = test.scene.insert(sphere, test.group_id, 2);
   return test;
}

ViewportCamera makeCamera()
{
   ViewportCamera camera;
   camera.position = glm::vec3(120.0f, -150.0f, 100.0f);
   camera.view = glm::lookAt(camera.position, glm::vec3(0.0f, 0.0f, 12.0f), glm::vec3(0.0f, 0.0f, 1.0f));
   const auto aspect = static_cast<float>(image_width) / static_cast<float>(image_height);
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), aspect, near_plane_mm, far_plane_mm);
   return camera;
}

glm::ivec2 projectToPixel(const ViewportCamera& camera, const glm::vec3& world)
{
   const auto clip = camera.projection * camera.view * glm::vec4(world, 1.0f);
   const auto ndc = glm::vec2(clip) / clip.w;
   return {static_cast<int>((ndc.x * 0.5f + 0.5f) * image_width), static_cast<int>((0.5f - ndc.y * 0.5f) * image_height)};
}
}  // namespace gpucheck
