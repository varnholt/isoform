// Checks the GPU part without the editor: renders a test scene to BMP files, samples and meshes its volume, and
// compiles the Shadertoy export. Usage: gpu_check [output folder]

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <string>
#include <vector>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/embeddedfiles.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "core/shadertoyexport.h"
#include "gpu/gl.h"
#include "gpu/shaderprogram.h"
#include "gpu/viewportrenderer.h"
#include "gpu/volumesampler.h"

namespace
{
constexpr int image_width = 512;
constexpr int image_height = 384;
constexpr int gl_major = 4;
constexpr int gl_minor = 5;
constexpr int rgba_channels = 4;
constexpr int bmp_header_size = 54;
constexpr int bmp_info_size = 40;
constexpr int bmp_bits_per_pixel = 24;
constexpr int bmp_row_alignment = 4;
constexpr float mesh_cell_size_mm = 0.5f;
constexpr int large_grid_samples = 512;
constexpr float search_half_extent_mm = 200.0f;
constexpr float field_of_view_degrees = 35.0f;
constexpr float near_plane_mm = 1.0f;
constexpr float far_plane_mm = 5000.0f;
constexpr float reduced_resolution_scale = 0.5f;
constexpr float orthographic_distance_mm = 1000.0f;
constexpr float orthographic_half_height_mm = 40.0f;
constexpr float twist_angle_degrees = 60.0f;
constexpr float twist_height_mm = 40.0f;
constexpr glm::vec3 sphere_center{22.0f, -22.0f, 26.0f};

struct TestScene
{
   Scene scene;
   int box_id = 0;
   int cylinder_id = 0;
   int sphere_id = 0;
   int group_id = 0;
};

void putLittleEndian(std::vector<unsigned char>& bytes, std::size_t offset, unsigned int value, int size)
{
   for (int i = 0; i < size; i++)
   {
      bytes[offset + static_cast<std::size_t>(i)] = static_cast<unsigned char>((value >> (8 * i)) & 0xFF);
   }
}

// writes bottom-up RGBA pixels (as OpenGL returns them) to a 24-bit BMP, which is stored bottom-up too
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

// a twisted group: a rounded box with a smooth-subtracted cylinder hole, plus a sphere
TestScene buildScene(const NodeLibrary& library)
{
   const auto& union_type = requireType(library, "union");
   const auto& subtract_smooth = requireType(library, "subtract_smooth");
   const auto& box_type = requireType(library, "box");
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
   setValue(box.shape, box_type, "size", glm::vec3(40.0f, 40.0f, 24.0f));
   setValue(box.shape, box_type, "rounding", glm::vec3(3.0f, 0.0f, 0.0f));
   box.transform.position = glm::vec3(0.0f, 0.0f, 12.0f);
   box.material.color = glm::vec3(0.55f, 0.62f, 0.75f);
   test.box_id = test.scene.insert(box, test.group_id, 0);

   auto cylinder = test.scene.makeShape(cylinder_type, subtract_smooth);
   setValue(cylinder.shape, cylinder_type, "radius", glm::vec3(9.0f, 0.0f, 0.0f));
   setValue(cylinder.shape, cylinder_type, "height", glm::vec3(40.0f, 0.0f, 0.0f));
   setValue(cylinder.operation, subtract_smooth, "radius", glm::vec3(2.0f, 0.0f, 0.0f));
   cylinder.transform.position = glm::vec3(0.0f, 0.0f, 12.0f);
   test.cylinder_id = test.scene.insert(cylinder, test.group_id, 1);

   auto sphere = test.scene.makeShape(sphere_type, union_type);
   setValue(sphere.shape, sphere_type, "radius", glm::vec3(11.0f, 0.0f, 0.0f));
   sphere.transform.position = sphere_center;
   sphere.material.color = glm::vec3(0.85f, 0.45f, 0.3f);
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

// returns the viewport pixel (origin top left) a world point projects to
glm::ivec2 projectToPixel(const ViewportCamera& camera, const glm::vec3& world)
{
   const auto clip = camera.projection * camera.view * glm::vec4(world, 1.0f);
   const auto ndc = glm::vec2(clip) / clip.w;
   return {static_cast<int>((ndc.x * 0.5f + 0.5f) * image_width), static_cast<int>((0.5f - ndc.y * 0.5f) * image_height)};
}

bool checkViewport(const TestScene& test, const NodeLibrary& library, const std::filesystem::path& folder)
{
   ViewportRenderer renderer;
   std::string error;
   if (!renderer.initialize(error))
   {
      std::printf("viewport: initialize failed:\n%s\n", error.c_str());
      return false;
   }

   const auto generated = generateSceneCode(test.scene, library, ParameterBinding::Live);
   for (const auto& message : generated.errors)
   {
      std::printf("viewport: generator message: %s\n", message.c_str());
   }
   if (!renderer.setScene(generated))
   {
      std::printf("viewport: scene shader failed:\n%s\n", renderer.compileError().c_str());
      return false;
   }

   const auto camera = makeCamera();
   ViewportSettings settings;
   settings.selected_object_id = test.box_id;
   settings.hovered_object_id = test.sphere_id;
   renderer.render(image_width, image_height, camera, settings);
   const auto image_path = folder / "gpu_check_viewport.bmp";
   writeBmp(image_path, image_width, image_height, readTexture(renderer.colorTexture(), image_width, image_height));
   std::printf("viewport: wrote %s\n", image_path.string().c_str());

   // the group's twist turns each height by angle * z / height, so the sphere centre (22, -22, 26) is rotated too
   const auto twist_radians = glm::radians(twist_angle_degrees * sphere_center.z / twist_height_mm);
   const glm::vec3 twisted_center{
      sphere_center.x * std::cos(twist_radians) - sphere_center.y * std::sin(twist_radians),
      sphere_center.x * std::sin(twist_radians) + sphere_center.y * std::cos(twist_radians),
      sphere_center.z
   };
   const auto sphere_pixel = projectToPixel(camera, twisted_center);
   const auto picked = renderer.pickObject(sphere_pixel.x, sphere_pixel.y);
   const auto position = renderer.pickPosition(sphere_pixel.x, sphere_pixel.y);
   std::printf(
      "viewport: pick at sphere centre pixel (%d, %d): object %d (sphere is %d)", sphere_pixel.x, sphere_pixel.y, picked, test.sphere_id
   );
   if (position)
   {
      std::printf(", surface at (%.2f, %.2f, %.2f) mm\n", position->x, position->y, position->z);
   }
   else
   {
      std::printf(", no surface\n");
   }
   std::printf("viewport: pick at top left corner (sky): object %d\n", renderer.pickObject(0, 0));

   // a parameter-only change must not recompile; the sphere grows and the picture changes
   auto grown = test.scene;
   auto* sphere = grown.find(test.sphere_id);
   setValue(sphere->shape, requireType(library, "sphere"), "radius", glm::vec3(14.0f, 0.0f, 0.0f));
   const auto regenerated = generateSceneCode(grown, library, ParameterBinding::Live);
   std::printf(
      "viewport: parameter change keeps the code: %s, setScene: %s\n",
      (regenerated.code == generated.code) ? "yes" : "no",
      renderer.setScene(regenerated) ? "ok" : "failed"
   );

   settings.resolution_scale = reduced_resolution_scale;
   renderer.render(image_width, image_height, camera, settings);
   const auto reduced_path = folder / "gpu_check_viewport_half.bmp";
   writeBmp(reduced_path, image_width, image_height, readTexture(renderer.colorTexture(), image_width, image_height));
   std::printf("viewport: wrote %s (half resolution, sphere radius 14)\n", reduced_path.string().c_str());

   // broken code must be rejected and the last good program kept
   GeneratedScene broken = regenerated;
   broken.code += "\nthis is not glsl;\n";
   const auto accepted = renderer.setScene(broken);
   std::printf(
      "viewport: broken code rejected: %s, log is %s\n", accepted ? "no" : "yes", renderer.compileError().empty() ? "empty" : "filled"
   );
   std::printf("viewport: log of the broken code:\n%s", renderer.compileError().c_str());

   // the last good program draws an orthographic front view
   ViewportCamera front;
   front.orthographic = true;
   front.position = glm::vec3(0.0f, -orthographic_distance_mm, 15.0f);
   front.view = glm::lookAt(front.position, glm::vec3(0.0f, 0.0f, 15.0f), glm::vec3(0.0f, 0.0f, 1.0f));
   const auto half_height = orthographic_half_height_mm;
   const auto half_width = half_height * static_cast<float>(image_width) / static_cast<float>(image_height);
   front.projection = glm::ortho(-half_width, half_width, -half_height, half_height, near_plane_mm, far_plane_mm);
   settings.resolution_scale = 1.0f;
   renderer.render(image_width, image_height, front, settings);
   const auto front_path = folder / "gpu_check_viewport_front.bmp";
   writeBmp(front_path, image_width, image_height, readTexture(renderer.colorTexture(), image_width, image_height));
   std::printf("viewport: wrote %s (orthographic front, drawn with the last good shader)\n", front_path.string().c_str());
   return true;
}

bool checkMesh(const TestScene& test, const NodeLibrary& library)
{
   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("mesh: initialize failed:\n%s\n", error.c_str());
      return false;
   }

   const auto generated = generateSceneCode(test.scene, library, ParameterBinding::Live);
   const Bounds search{glm::vec3(-search_half_extent_mm), glm::vec3(search_half_extent_mm)};
   const auto bounds = sampler.findBounds(generated, search, error);
   if (!bounds)
   {
      std::printf("mesh: no bounds found%s%s\n", error.empty() ? "" : ": ", error.c_str());
      return false;
   }
   std::printf(
      "mesh: bounds (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f) mm\n",
      bounds->min.x,
      bounds->min.y,
      bounds->min.z,
      bounds->max.x,
      bounds->max.y,
      bounds->max.z
   );

   DistanceGrid grid;
   grid.cell_size = mesh_cell_size_mm;
   grid.origin = bounds->min;
   grid.size = glm::ivec3(glm::ceil((bounds->max - bounds->min) / grid.cell_size)) + 1;
   if (!sampler.sample(generated, grid, error))
   {
      std::printf("mesh: sampling failed:\n%s\n", error.c_str());
      return false;
   }
   const auto mesh = polygonize(grid);

   // the largest grid the exporter offers must work too; it is sampled in slabs
   DistanceGrid large;
   large.size = glm::ivec3(large_grid_samples);
   large.origin = bounds->min;
   large.cell_size = std::max({bounds->max.x - bounds->min.x, bounds->max.y - bounds->min.y, bounds->max.z - bounds->min.z}) /
                     static_cast<float>(large_grid_samples - 1);
   const auto start = std::chrono::steady_clock::now();
   const auto large_ok = sampler.sample(generated, large, error);
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
   std::printf("mesh: %d^3 grid sampled: %s in %.2f s\n", large_grid_samples, large_ok ? "ok" : error.c_str(), seconds);
   std::printf(
      "mesh: grid %d x %d x %d, %zu triangles, watertight: %s, volume %.1f mm^3\n",
      grid.size.x,
      grid.size.y,
      grid.size.z,
      mesh.triangleCount(),
      mesh.isWatertight() ? "yes" : "no",
      mesh.volume()
   );
   return true;
}

// compiles the export as GLSL ES 3.00 (desktop GL 4.3+ accepts it) and renders it once
bool checkShadertoy(const TestScene& test, const NodeLibrary& library, const std::filesystem::path& folder)
{
   ShadertoyOptions options;
   const auto shadertoy = exportShadertoy(test.scene, library, options);
   {
      std::ofstream file(folder / "gpu_check_shadertoy.glsl");
      file << shadertoy;
   }

   const std::string es_header = "#version 300 es\n";
   // the inputs Shadertoy declares in front of every shader
   const std::string fragment_prelude =
      "precision highp float;\n"
      "precision highp int;\n"
      "uniform vec3 iResolution;\n"
      "uniform float iTime;\n"
      "uniform float iTimeDelta;\n"
      "uniform float iFrameRate;\n"
      "uniform int iFrame;\n"
      "uniform vec4 iMouse;\n"
      "uniform vec4 iDate;\n"
      "uniform sampler2D iChannel0;\n"
      "uniform sampler2D iChannel1;\n"
      "uniform sampler2D iChannel2;\n"
      "uniform sampler2D iChannel3;\n"
      "#line 1 1\n";
   const std::string fragment_main =
      "\nout vec4 shadertoy_color;\n"
      "void main()\n"
      "{\n"
      "   mainImage(shadertoy_color, gl_FragCoord.xy);\n"
      "}\n";
   const auto fullscreen = embeddedText("shaders/fullscreen.glsl");

   ShaderProgram program;
   std::string log;
   if (!program.buildGraphics({es_header, fullscreen}, {es_header, fragment_prelude, shadertoy, fragment_main}, log))
   {
      std::printf("shadertoy: GLSL ES 3.00 compile failed:\n%s\n", log.c_str());
      return false;
   }
   std::printf("shadertoy: GLSL ES 3.00 compile ok (%zu characters)\n", shadertoy.size());

   GLuint texture = 0;
   glCreateTextures(GL_TEXTURE_2D, 1, &texture);
   glTextureStorage2D(texture, 1, GL_RGBA8, image_width, image_height);
   GLuint framebuffer = 0;
   glCreateFramebuffers(1, &framebuffer);
   glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture, 0);
   GLuint vertex_array = 0;
   glCreateVertexArrays(1, &vertex_array);

   glProgramUniform3f(program.id(), program.uniformLocation("iResolution"), image_width, image_height, 1.0f);
   glProgramUniform1f(program.id(), program.uniformLocation("iTime"), 0.0f);
   glProgramUniform4f(program.id(), program.uniformLocation("iMouse"), 0.0f, 0.0f, 0.0f, 0.0f);
   glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
   glViewport(0, 0, image_width, image_height);
   glBindVertexArray(vertex_array);
   glUseProgram(program.id());
   glDrawArrays(GL_TRIANGLES, 0, 3);
   glUseProgram(0);
   glBindFramebuffer(GL_FRAMEBUFFER, 0);

   const auto image_path = folder / "gpu_check_shadertoy.bmp";
   writeBmp(image_path, image_width, image_height, readTexture(texture, image_width, image_height));
   std::printf("shadertoy: wrote %s\n", image_path.string().c_str());

   glDeleteVertexArrays(1, &vertex_array);
   glDeleteFramebuffers(1, &framebuffer);
   glDeleteTextures(1, &texture);
   return true;
}
}  // namespace

int main(int argc, char** argv)
{
   const std::filesystem::path folder = (argc > 1) ? std::filesystem::path(argv[1]) : std::filesystem::current_path();

   if (glfwInit() == GLFW_FALSE)
   {
      std::printf("GLFW could not start\n");
      return EXIT_FAILURE;
   }
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, gl_major);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, gl_minor);
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
   auto* window = glfwCreateWindow(image_width, image_height, "gpu check", nullptr, nullptr);
   if (window == nullptr)
   {
      std::printf("no OpenGL %d.%d core context\n", gl_major, gl_minor);
      glfwTerminate();
      return EXIT_FAILURE;
   }
   glfwMakeContextCurrent(window);

   std::string missing;
   if (!loadGlFunctions(missing))
   {
      std::printf("missing OpenGL functions: %s\n", missing.c_str());
      return EXIT_FAILURE;
   }
   std::printf(
      "OpenGL: %s, %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), reinterpret_cast<const char*>(glGetString(GL_VERSION))
   );

   NodeLibrary library;
   for (const auto& message : library.loadEmbedded())
   {
      std::printf("library: %s\n", message.c_str());
   }
   const auto test = buildScene(library);

   auto ok = checkViewport(test, library, folder);
   ok = checkMesh(test, library) && ok;
   ok = checkShadertoy(test, library, folder) && ok;

   glfwDestroyWindow(window);
   glfwTerminate();
   std::printf("%s\n", ok ? "all checks ran" : "some checks failed");
   return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
