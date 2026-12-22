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

#include <thread>
#include "core/embeddedfiles.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/outlinecurve.h"
#include "core/remesh.h"
#include "core/retopology.h"
#include "core/samplingregion.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "core/shadertoyexport.h"
#include "gpu/gl.h"
#include "gpu/latestshaderbuild.h"
#include "gpu/materialpreview.h"
#include "gpu/scenebounds.h"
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
// the twisted test scene is about 85 mm across; a box much larger means the twist's halo was taken for surface
constexpr float twist_search_half_extent_mm = 2000.0f;
constexpr float twisted_scene_max_size_mm = 120.0f;
constexpr float reference_cell_mm = 1.0f;
constexpr float reference_half_extent_mm = 100.0f;
// culling checks: far-away cutters and a grid around everything
constexpr float far_offset_mm = 150.0f;
constexpr float side_offset_mm = 90.0f;
constexpr float small_radius_mm = 8.0f;
constexpr float comparison_cell_mm = 1.0f;
constexpr float near_surface_mm = 2.0f;  // distances and ids must match exactly within this band
constexpr float value_tolerance_mm = 1e-3f;
// cutter bounds check: balls of this radius, cutters much larger
constexpr float cutter_ball_radius_mm = 10.0f;
constexpr float cutter_far_radius_mm = 60.0f;
constexpr float cutter_group_offset_mm = 40.0f;
constexpr float cutter_bounds_slack_mm = 2.0f;
constexpr float cutter_floor_depth_mm = 500.0f;
// outline check: a U of this size, extruded this high
constexpr float outline_size_mm = 30.0f;
constexpr float outline_height_mm = 10.0f;
constexpr float outline_convex_rounding_mm = 6.0f;
constexpr float outline_concave_rounding_mm = 4.0f;
constexpr float outline_tolerance_mm = 1e-3f;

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
   for (const auto& message : generated.warnings)
   {
      std::printf("viewport: generator warning: %s\n", message.c_str());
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
   const auto original = readTexture(renderer.colorTexture(), image_width, image_height);
   writeBmp(image_path, image_width, image_height, original);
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
   if (picked != test.sphere_id || renderer.pollHover(sphere_pixel.x, sphere_pixel.y) != picked)
   {
      return false;
   }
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

   // Place a camera-facing quad on the picked surface. Its diagonal should
   // change the image without affecting picks or surviving overlay removal.
   if (!position)
   {
      return false;
   }
   const auto axes = glm::transpose(glm::mat3(camera.view));
   const auto x = axes[0] * 2.23f;
   const auto y = axes[1] * 1.77f;
   auto quad = std::make_shared<PolygonMesh>();
   quad->positions = {*position - x - y, *position + x - y, *position + x + y, *position - x + y};
   quad->faces.push_back({{0, 1, 2, 3}});
   settings.wire = {quad, 2.f};
   auto renderWire = [&]()
   {
      renderer.render(image_width, image_height, camera, settings);
      return readTexture(renderer.colorTexture(), image_width, image_height);
   };
   const auto outline = renderWire();
   settings.wire.diagonals = true;
   const auto diagonal = renderWire();
   if (outline == original || diagonal == outline || renderer.pickObject(sphere_pixel.x, sphere_pixel.y) != picked)
   {
      std::printf("viewport: wire overlay failed %d %d\n", outline == original, diagonal == outline);
      return false;
   }
   auto layers = std::make_shared<PolygonMesh>(*quad);
   const auto rear = *position - axes[2] * 0.1f;
   layers->positions.insert(layers->positions.end(), {rear - x * 0.5f, rear + x * 0.5f, rear + y * 0.5f});
   layers->faces.push_back({{4, 5, 6, 6}});
   settings.wire.mesh = layers;
   settings.wire.diagonals = false;
   if (renderWire() != outline)
   {
      std::printf("viewport: rear edges leaked through the front face\n");
      return false;
   }
   settings.wire = {};
   if (renderWire() != original)
   {
      return false;
   }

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

   // Leave the grown sphere behind, then undo a structural edit with a different build pending.
   const ObjectBoundsMap boxes;
   const auto empty = generateSceneCode(Scene(), library, ParameterBinding::Live, &boxes);
   auto pending = empty;
   pending.code += "\n// pending edit\n";
   if (!renderer.requestScene(empty, false) || renderer.sceneBuildProgress().building)
   {
      std::printf("viewport: empty scene scheduled a redundant build\n");
      return false;
   }
   renderer.render(image_width, image_height, camera, settings);
   if (renderer.pickObject(sphere_pixel.x, sphere_pixel.y) != -1)
   {
      std::printf("viewport: empty scene retained a pick from the previous scene\n");
      return false;
   }
   if (!renderer.requestScene(pending, true) || !renderer.sceneBuildProgress().building || !renderer.requestScene(generated, false) ||
       renderer.sceneBuildProgress().building || renderer.pollScene().has_value())
   {
      std::printf("viewport: cached scene did not replace pending build immediately\n");
      return false;
   }
   renderer.render(image_width, image_height, camera, settings);
   if (renderer.pickObject(sphere_pixel.x, sphere_pixel.y) != picked)
   {
      std::printf("viewport: restored scene retained an empty pick at the same pixel\n");
      return false;
   }
   if (readTexture(renderer.colorTexture(), image_width, image_height) != original || !renderer.requestScene(empty, true) ||
       renderer.sceneBuildProgress().building || !renderer.requestScene(regenerated, true) || renderer.sceneBuildProgress().building)
   {
      std::printf("viewport: cached shader or live parameters were not restored\n");
      return false;
   }
   std::printf("viewport: shader cache restored scene and live parameters\n");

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

// A ray can leave glass through the back of an opaque part touching it.
// Toggle the grid at the central pixel to distinguish transmission from a leak.
bool checkGlassGrid(const NodeLibrary& library)
{
   ViewportRenderer renderer;
   std::string error;
   if (!renderer.initialize(error))
   {
      return false;
   }
   ViewportCamera camera;
   camera.orthographic = true;
   camera.position = {0, 0, 100};
   camera.view = glm::lookAt(camera.position, glm::vec3(0), glm::vec3(0, 1, 0));
   camera.projection = glm::ortho(-15.f, 15.f, -15.f, 15.f, 0.1f, 200.f);
   const auto& sphere = requireType(library, "sphere");
   const auto& op = requireType(library, "union");
   constexpr int size = 65;
   // The front view backs away while bounds refresh. At the same zoom the
   // silhouette and picked surface must not move with the clipping planes.
   Scene probe;
   auto ball = probe.makeShape(sphere, op);
   setValue(ball.shape, sphere, "radius", glm::vec3(10, 0, 0));
   probe.insert(ball, 0, 0);
   if (!renderer.setScene(generateSceneCode(probe, library, ParameterBinding::Live)))
   {
      return false;
   }
   for (float distance : {100.0f, 2000.0f})
   {
      auto view = camera;
      view.position.z = distance;
      view.view = glm::lookAt(view.position, glm::vec3(0), glm::vec3(0, 1, 0));
      view.projection = glm::ortho(-15.f, 15.f, -15.f, 15.f, 0.1f, 2 * distance);
      renderer.render(size, size, view, {});
      const auto hit = renderer.pickPosition(size / 2, size / 2);
      // 22 pixels from center is 10.15 mm, just outside the sphere.
      if (!hit || std::abs(hit->z - 10.0f) > 0.02f || renderer.pickObject(size / 2 + 22, size / 2) != -1)
      {
         std::printf("Orthographic pick failed at %.0f mm\n", distance);
         return false;
      }
   }
   // Replace a one-pixel BMP without changing shader code, then check a planar decal.
   auto& material = probe.find(ball.id)->material;
   material = {basicMaterial(library, glm::vec3(0.5f), 0.5f, 0.f)};
   auto& image = material.front().image;
   for (int mode : {0, 1, 2})
   {
      std::string bmp(58, 0);
      bmp[0] = 'B';
      bmp[1] = 'M';
      bmp[2] = 58;
      bmp[10] = 54;
      bmp[14] = 40;
      bmp[18] = 1;
      bmp[22] = 1;
      bmp[26] = 1;
      bmp[28] = 24;
      bmp[mode == 1 ? 55 : 56] = static_cast<char>(255);
      image.bytes = std::make_shared<const std::string>(bmp);
      image.projection = mode == 2 ? 3 : 0;
      image.repeat = mode != 2;
      if (!renderer.setScene(generateSceneCode(probe, library, ParameterBinding::Live)))
      {
         return false;
      }
      renderer.render(size, size, camera, {});
      const auto pixels = readTexture(renderer.colorTexture(), size, size);
      const auto center = (size * size / 2) * 4;
      if (pixels[center + (mode == 1 ? 1 : 0)] <= pixels[center + (mode == 1 ? 0 : 1)])
      {
         std::printf("Image mapping failed in mode %d\n", mode);
         return false;
      }
   }
   image.x = 100;
   if (!renderer.setScene(generateSceneCode(probe, library, ParameterBinding::Live)))
   {
      return false;
   }
   renderer.render(size, size, camera, {});
   const auto uncovered = readTexture(renderer.colorTexture(), size, size);
   const auto pixel = (size * size / 2) * 4;
   if (std::abs(int(uncovered[pixel]) - int(uncovered[pixel + 1])) > 15)
   {
      std::printf("Non-repeating image did not reveal the base material\n");
      return false;
   }
   std::printf("Image mapping passed\n");
   for (int backing : {0, 1, 2})
   {
      Scene scene;
      auto glass = scene.makeShape(sphere, op);
      glass.transform.position.z = 40;
      MaterialLayer layer;
      layer.look = NodeInstance::fromType(requireType(library, "glass"));
      glass.material.push_back(layer);
      scene.insert(glass, 0, 0);
      if (backing)
      {
         auto solid = scene.makeShape(sphere, op);
         solid.transform.position.z = backing == 1 ? 15.0f : 25.0f;
         scene.insert(solid, 0, 1);
      }
      if (!renderer.setScene(generateSceneCode(scene, library, ParameterBinding::Live)))
      {
         return false;
      }
      for (bool draft : {false, true})
      {
         ViewportSettings settings;
         settings.draft = draft;
         settings.show_grid = false;
         renderer.render(size, size, camera, settings);
         const auto off = readTexture(renderer.colorTexture(), size, size);
         settings.show_grid = true;
         renderer.render(size, size, camera, settings);
         const auto on = readTexture(renderer.colorTexture(), size, size);
         constexpr int center = (size * size / 2) * 4;
         const bool visible = !std::equal(off.begin() + center, off.begin() + center + 3, on.begin() + center);
         if (visible != (backing == 0) || renderer.pickObject(size / 2, size / 2) != glass.id)
         {
            std::printf("Glass grid failed for backing %d, draft %d\n", backing, draft);
            return false;
         }
      }
   }
   std::printf("Glass grid: clear, separate and touching backing passed in both shading modes\n");
   return true;
}

bool checkVolumeSlabs()
{
   VolumeSampler sampler;
   std::string error;
   GeneratedScene plane;
   plane.code = "float map(vec3 p) { return p.z; }\n";
   DistanceGrid grid;
   grid.origin = glm::vec3(0, 0, -7);
   grid.cell_size = 0.5f;
   grid.size = {256, 256, 131};
   if (!sampler.initialize(error) || !sampler.sample(plane, grid, error))
   {
      std::printf("slab sampling failed: %s\n", error.c_str());
      return false;
   }
   for (int z = 0; z < grid.size.z; ++z)
   {
      if (grid.at(0, 0, z) != grid.origin.z + z * grid.cell_size)
      {
         std::printf("wrong sample at layer %d\n", z);
         return false;
      }
   }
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

   auto previewGrid = gridAround(*bounds, 2.f);
   Mesh source;
   if (!sampler.mesh(generated, previewGrid, source, error))
   {
      std::printf("Retopology sampling failed: %s\n", error.c_str());
      return false;
   }
   const auto before = source.triangleCount();
   auto reduced = remesh(previewGrid, {before / 2, 40.f, 2}, std::move(source));
   if (!reduced)
   {
      std::printf("Retopology failed: %s\n", reduced.error().c_str());
      return false;
   }
   const auto paired = pairTriangles(reduced->mesh);
   if (!paired || !paired->triangulate().isWatertight() || reduced->mesh.triangleCount() >= before)
   {
      std::printf("Retopology failed to produce a smaller closed mesh\n");
      return false;
   }
   std::printf("Retopology: %zu to %zu triangles, %zu faces\n", before, reduced->mesh.triangleCount(), paired->faces.size());

   // Exercise the same selected-object path as the editor with a narrow neck and a flared cap.
   Scene deck;
   auto stick = deck.makeShape(requireType(library, "steam_deck_stick"), requireType(library, "union"));
   const glm::vec3 centre(102.8f, 34.5f, 0.f);
   stick.transform.position = centre;
   const int stickId = deck.insert(stick, 0, 0);
   auto field = generateObjectCode(deck, library, stickId);
   auto region = sampler.findBounds(field, surfaceSearchBox(deck), error);
   if (!region)
   {
      return false;
   }
   auto stickGrid = gridAround(*region, 0.5f);
   Mesh raw;
   if (!sampler.mesh(field, stickGrid, raw, error))
   {
      return false;
   }
   auto result = remesh(stickGrid, {8000, 40.f, 2}, std::move(raw));
   if (!result)
   {
      std::printf("Stick reduction failed: %s\n", result.error().c_str());
      return false;
   }
   float neck = 0, lip = 0;
   for (auto point : result->mesh.positions)
   {
      const auto p = point - centre;
      const float radius = glm::length(glm::vec2(p));
      if (p.z > 6.f && p.z < 7.5f)
      {
         neck = std::max(neck, radius);
      }
      if (p.z > 9.f && p.z < 10.f)
      {
         lip = std::max(lip, radius);
      }
   }
   std::printf("Stick retopology: %zu triangles, neck %.3f mm, lip %.3f mm\n", result->mesh.triangleCount(), neck, lip);
   const auto faces = pairTriangles(result->mesh);
   if (!faces || !faces->triangulate().isWatertight() || std::abs(neck - 4.7285f) > 0.25f || std::abs(lip - 8.05f) > 0.5f)
   {
      return false;
   }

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

// Twist shrinks distances far from its axis; the measured box must still be close to the real object and hold every
// inside sample of a fine reference grid.
bool checkTwistBounds(const TestScene& test, const NodeLibrary& library)
{
   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("twist bounds: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto generated = generateSceneCode(test.scene, library, ParameterBinding::Live);
   const auto start = std::chrono::steady_clock::now();
   const auto box =
      sampler.findBounds(generated, Bounds{glm::vec3(-twist_search_half_extent_mm), glm::vec3(twist_search_half_extent_mm)}, error);
   const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   if (!box)
   {
      std::printf("twist bounds: nothing found %s\n", error.c_str());
      return false;
   }

   DistanceGrid grid;
   grid.cell_size = reference_cell_mm;
   grid.origin = glm::vec3(-reference_half_extent_mm);
   grid.size = glm::ivec3(static_cast<int>(2.0f * reference_half_extent_mm / reference_cell_mm) + 1);
   if (!sampler.sample(generated, grid, error))
   {
      std::printf("twist bounds: reference sampling failed:\n%s\n", error.c_str());
      return false;
   }
   auto all_inside_held = true;
   for (int z = 0; z < grid.size.z; z++)
   {
      for (int y = 0; y < grid.size.y; y++)
      {
         for (int x = 0; x < grid.size.x; x++)
         {
            const auto position = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
            const auto held = glm::all(glm::greaterThanEqual(position, box->min)) && glm::all(glm::lessThanEqual(position, box->max));
            all_inside_held = all_inside_held && ((grid.at(x, y, z) > 0.0f) || held);
         }
      }
   }
   const auto size = box->max - box->min;
   const auto tight = std::max({size.x, size.y, size.z}) < twisted_scene_max_size_mm;
   std::printf(
      "twist bounds: %.1f x %.1f x %.1f mm in %.1f ms, holds every inside sample: %s, tight: %s\n",
      size.x,
      size.y,
      size.z,
      milliseconds,
      all_inside_held ? "yes" : "no",
      tight ? "yes" : "no"
   );
   return all_inside_held && tight;
}

// samples mapSurface's object id at every grid point into a buffer
std::vector<float> sampleObjectIds(const GeneratedScene& scene, const DistanceGrid& grid)
{
   constexpr auto id_sampler_code = R"(
layout(local_size_x = 64) in;
layout(std430, binding = 1) writeonly buffer SampledIds
{
   float ids[];
};
uniform vec3 u_origin;
uniform float u_cell_size;
uniform ivec3 u_size;
void main()
{
   int index = int(gl_GlobalInvocationID.x);
   if (index >= u_size.x * u_size.y * u_size.z)
   {
      return;
   }
   ivec3 k = ivec3(index % u_size.x, (index / u_size.x) % u_size.y, index / (u_size.x * u_size.y));
   ids[index] = mapSurface(u_origin + vec3(k) * u_cell_size).object_id;
}
)";
   constexpr int group_size = 64;
   ShaderProgram program;
   std::string log;
   if (!program.buildCompute({"#version 450\n", scene.code, id_sampler_code}, log))
   {
      std::printf("culling: id sampler failed:\n%s\n", log.c_str());
      return {};
   }
   const auto count = static_cast<std::size_t>(grid.size.x) * static_cast<std::size_t>(grid.size.y) * static_cast<std::size_t>(grid.size.z);
   GLuint buffers[2] = {0, 0};
   glCreateBuffers(2, buffers);
   glNamedBufferData(
      buffers[0],
      static_cast<GLsizeiptr>(std::max<std::size_t>(scene.parameters.size(), 1) * sizeof(float)),
      scene.parameters.empty() ? nullptr : scene.parameters.data(),
      GL_DYNAMIC_DRAW
   );
   glNamedBufferData(buffers[1], static_cast<GLsizeiptr>(count * sizeof(float)), nullptr, GL_DYNAMIC_READ);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffers[0]);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buffers[1]);
   glProgramUniform3f(program.id(), program.uniformLocation("u_origin"), grid.origin.x, grid.origin.y, grid.origin.z);
   glProgramUniform1f(program.id(), program.uniformLocation("u_cell_size"), grid.cell_size);
   glProgramUniform3i(program.id(), program.uniformLocation("u_size"), grid.size.x, grid.size.y, grid.size.z);
   glUseProgram(program.id());
   glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
   glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
   std::vector<float> ids(count);
   glGetNamedBufferSubData(buffers[1], 0, static_cast<GLsizeiptr>(count * sizeof(float)), ids.data());
   glUseProgram(0);
   glDeleteBuffers(2, buffers);
   return ids;
}

// adds a far subtracted sphere, a group whose intersecting cutter is far away and a far added sphere to the test scene
Scene cullingScene(const TestScene& test, const NodeLibrary& library)
{
   auto scene = test.scene;
   const auto& sphere_type = requireType(library, "sphere");
   const auto add_sphere = [&](const char* operation, const glm::vec3& position, int parent)
   {
      auto sphere = scene.makeShape(sphere_type, requireType(library, operation));
      setValue(sphere.shape, sphere_type, "radius", glm::vec3(small_radius_mm, 0.0f, 0.0f));
      sphere.transform.position = position;
      scene.insert(sphere, parent, static_cast<int>(scene.find(parent)->children.size()));
   };
   add_sphere("subtract_smooth", {far_offset_mm, 0.0f, 12.0f}, 0);
   const auto group =
      scene.insert(scene.makeGroup("Clipped", requireType(library, "union")), 0, static_cast<int>(scene.root().children.size()));
   add_sphere("union", {0.0f, side_offset_mm, 10.0f}, group);
   add_sphere("intersect", {-far_offset_mm, side_offset_mm, 10.0f}, group);
   add_sphere("union", {0.0f, -side_offset_mm, 10.0f}, 0);
   return scene;
}

// a ball with big cutters (a subtracted sphere and half space), a ball clipped by a large sphere, and a floor (an
// added half space) that keeps the scene as a whole from being measured, so its box is built from its members' boxes
Scene cutterScene(const NodeLibrary& library)
{
   Scene scene;
   const auto add = [&](const char* shape, const char* operation, const glm::vec3& position, float radius, int parent)
   {
      const auto& type = requireType(library, shape);
      auto object = scene.makeShape(type, requireType(library, operation));
      if (radius > 0.0f)
      {
         setValue(object.shape, type, "radius", glm::vec3(radius, 0.0f, 0.0f));
      }
      object.transform.position = position;
      scene.insert(object, parent, static_cast<int>(scene.find(parent)->children.size()));
   };
   add("sphere", "union", {0.0f, 0.0f, 0.0f}, cutter_ball_radius_mm, 0);
   add("sphere", "subtract", {cutter_far_radius_mm, 0.0f, 0.0f}, cutter_far_radius_mm, 0);
   add("half_space", "subtract", {0.0f, 0.0f, -cutter_ball_radius_mm}, 0.0f, 0);
   const auto group =
      scene.insert(scene.makeGroup("Clipped", requireType(library, "union")), 0, static_cast<int>(scene.root().children.size()));
   add("sphere", "union", {0.0f, cutter_group_offset_mm, 0.0f}, cutter_ball_radius_mm, group);
   add("sphere", "intersect", {0.0f, cutter_group_offset_mm, 0.0f}, cutter_far_radius_mm, group);
   add("half_space", "union", {0.0f, 0.0f, -cutter_floor_depth_mm}, 0.0f, 0);
   return scene;
}

bool checkUnionBounds(const NodeLibrary& library)
{
   Scene scene;
   const auto& sphere = requireType(library, "sphere");
   const auto& add = requireType(library, "union");
   const auto a = scene.insert(scene.makeShape(sphere, add), 0, 0);
   const auto b = scene.insert(scene.makeShape(sphere, add), 0, 1);
   SceneBounds bounds;
   for (float x : {51.0f, -72.0f})
   {
      scene.find(b)->transform.position.x = x;
      bounds.measureAll(scene, library);
      const auto left = bounds.boundsOf(a);
      const auto right = bounds.boundsOf(b);
      const auto whole = bounds.sceneBounds();
      if (!left || !right || !whole || whole->min != glm::min(left->min, right->min) || whole->max != glm::max(left->max, right->max) ||
          whole->min.x > x || whole->max.x < x)
      {
         return false;
      }
   }
   scene.find(b)->visible = false;
   bounds.measureAll(scene, library);
   const auto only = bounds.boundsOf(a);
   const auto whole = bounds.sceneBounds();
   return only && whole && !bounds.boundsOf(b) && only->min == whole->min && only->max == whole->max;
}

// what only cuts must never make the scene's box bigger
bool checkCutterBounds(const NodeLibrary& library)
{
   std::string error;
   if (!loadGlFunctions(error))
   {
      std::printf("cutter bounds: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   SceneBounds bounds;
   bounds.measureAll(cutterScene(library), library);
   const auto box = bounds.sceneBounds();
   const auto reach = cutter_ball_radius_mm + cutter_bounds_slack_mm;
   const auto held = box.has_value() && glm::all(glm::greaterThanEqual(box->min, glm::vec3(-reach))) &&
                     glm::all(glm::lessThanEqual(box->max, glm::vec3(reach, cutter_group_offset_mm + reach, reach)));
   std::printf("cutter bounds: cutters left out of the scene box: %s\n", held ? "yes" : "no");
   bounds.update(Scene(), library, 0.0f);
   const bool empty = bounds.isComplete() && !bounds.sceneBounds() && bounds.objectBounds().empty();
   std::printf("empty bounds: complete immediately with no stale boxes: %s\n", empty ? "yes" : "no");
   return held && empty;
}

// skipping far objects must not change the surface: same signs everywhere, same distances and ids near the surface
bool checkCulling(const TestScene& test, const NodeLibrary& library)
{
   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("culling: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto scene = cullingScene(test, library);
   SceneBounds bounds;
   const auto start = std::chrono::steady_clock::now();
   bounds.measureAll(scene, library);
   const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   std::printf("culling: measured %zu objects in %.1f ms\n", bounds.objectBounds().size(), milliseconds);

   const auto plain = generateSceneCode(scene, library, ParameterBinding::Live);
   const auto culled = generateSceneCode(scene, library, ParameterBinding::Live, &bounds.objectBounds());
   DistanceGrid reference;
   reference.cell_size = comparison_cell_mm;
   reference.origin = glm::vec3(-far_offset_mm - 2.0f * small_radius_mm, -side_offset_mm - 2.0f * small_radius_mm, -small_radius_mm);
   reference.size = glm::ivec3((-2.0f * reference.origin) / comparison_cell_mm) + 1;
   reference.size.z = static_cast<int>(4.0f * twist_height_mm / comparison_cell_mm);
   auto skipped = reference;
   if (!sampler.sample(plain, reference, error) || !sampler.sample(culled, skipped, error))
   {
      std::printf("culling: sampling failed:\n%s\n", error.c_str());
      return false;
   }
   const auto plain_ids = sampleObjectIds(plain, reference);
   const auto culled_ids = sampleObjectIds(culled, reference);
   if (plain_ids.empty() || culled_ids.empty())
   {
      return false;
   }

   std::size_t sign_changes = 0;
   std::size_t value_changes = 0;
   std::size_t id_changes = 0;
   std::size_t near_samples = 0;
   std::size_t lower_values = 0;
   for (std::size_t i = 0; i < reference.values.size(); ++i)
   {
      const auto a = reference.values[i];
      const auto b = skipped.values[i];
      sign_changes += ((a > 0.0f) != (b > 0.0f)) ? 1 : 0;
      lower_values += (b > a + value_tolerance_mm) ? 1 : 0;
      if (std::abs(a) < near_surface_mm)
      {
         ++near_samples;
         value_changes += (std::abs(a - b) > value_tolerance_mm) ? 1 : 0;
         id_changes += (plain_ids[i] != culled_ids[i]) ? 1 : 0;
      }
   }
   std::printf(
      "culling: %zu samples, %zu near the surface; sign changes %zu, near-surface distance changes %zu, id changes %zu, "
      "values above the plain field %zu\n",
      reference.values.size(),
      near_samples,
      sign_changes,
      value_changes,
      id_changes,
      lower_values
   );
   return (sign_changes == 0) && (value_changes == 0) && (id_changes == 0) && (lower_values == 0) && (near_samples > 0);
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

// compiles every primitive and profile of the library on its own, so a broken node file shows up here
// renders the preview ball of one material and checks the ball shows: the centre differs from the background beside it
bool checkMaterialPreview(const NodeLibrary& library, const std::filesystem::path& folder)
{
   constexpr int size = 96;
   constexpr int min_difference = 24;
   MaterialPreview preview;
   std::string error;
   const auto start = std::chrono::steady_clock::now();
   if (!preview.initialize(error))
   {
      std::printf("material preview: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
   std::printf("material preview: initialized in %.3f ms\n", elapsed.count());
   auto ready = preview.pollPreview(library, "metal", size);
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (!ready && std::chrono::steady_clock::now() < deadline)
   {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      ready = preview.pollPreview(library, "metal", size);
   }
   const auto texture = ready.value_or(0);
   if (texture == 0)
   {
      std::printf("material preview: the metal ball did not render\n");
      return false;
   }
   const auto pixels = readTexture(texture, size, size);
   if (preview.render(library, "metal", size) != texture || readTexture(texture, size, size) != pixels)
   {
      std::printf("material preview: asynchronous and cached renders differ\n");
      return false;
   }
   LayerPreview live;
   std::vector<MaterialLayer> layers{basicMaterial(library, glm::vec3(1, 0, 0), 0.5f, 0.f)};
   const auto renderLive = [&]() -> unsigned int
   {
      if (!live.request(library, layers, error))
      {
         return 0;
      }
      const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(15);
      while (std::chrono::steady_clock::now() < limit)
      {
         if (auto result = live.poll(0, 0))
         {
            return *result;
         }
         std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      return 0;
   };
   const auto red = renderLive();
   if (!red)
   {
      return false;
   }
   const auto first = readTexture(red, 320, 320);
   layers.push_back(basicMaterial(library, glm::vec3(0, 1, 0), 0.5f, 0.f));
   const auto green = renderLive();
   if (!green)
   {
      return false;
   }
   const auto second = readTexture(green, 320, 320);
   const int mid = (160 * 320 + 160) * 4;
   if (first[mid] <= first[mid + 1] || second[mid] >= second[mid + 1])
   {
      return false;
   }
   layers.back().amount = 0;
   const auto updated = renderLive();
   if (!updated || readTexture(updated, 320, 320) != first)
   {
      return false;
   }
   const auto rotated = live.poll(1, 0.2f).value_or(0);
   if (!rotated || readTexture(rotated, 320, 320) == first)
   {
      return false;
   }
   std::printf("Live material layers and rotation passed\n");
   writeBmp(folder / "gpu_check_material.bmp", size, size, pixels);
   const auto at = [&](int x, int y) { return static_cast<std::size_t>((y * size + x) * rgba_channels); };
   const auto centre = at(size / 2, size / 2);
   const auto beside = at(1, size / 2);
   int difference = 0;
   for (int channel = 0; channel < 3; ++channel)
   {
      difference += std::abs(static_cast<int>(pixels[centre + channel]) - static_cast<int>(pixels[beside + channel]));
   }
   const bool ok = (difference >= min_difference);
   std::printf("material preview: centre differs from the background by %d (%s)\n", difference, ok ? "ball visible" : "FAILED: empty");
   return ok;
}

// Outlines, extruded, sampled at their mid height. A U of corners: signs inside the arms and in the notch, the
// exact distances there, a rounded convex corner (outside between arc and corner) and a rounded concave one (inside
// there). A leaf of smooth points with a sharp tip and a rounded corner: the outline passes through every smooth
// point. Every sample of both must match the CPU outline the editor draws (src/core/outlinecurve.cpp), and
// neighbouring samples never differ by more than their spacing, so marching can trust the distance. The points run
// one way, then the other: the order must not matter.
bool checkOutlineDistances(const NodeLibrary& library)
{
   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("outline: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   struct Expected
   {
      float x;
      float y;
      float distance;
   };
   struct Case
   {
      const char* name;
      std::vector<glm::vec3> points;
      std::vector<Expected> expected;
   };
   const float smooth = outlinecurve::smooth;
   // the convex fillet's circle has its centre at (24, 6), the concave one's at (16, 14)
   std::vector<Case> cases = {
      {"Bezier",
       {{0, 6, 0}, {10, -2, outlinecurve::handle}, {20, -2, outlinecurve::handle}, {30, 6, 0}, {30, 30, 0}, {0, 30, 0}},
       {{15, 0, 0}, {15, -2, 2}, {15, 30, 0}}},
      {"U",
       {
          {0.0f, 0.0f, 0.0f},
          {outline_size_mm, 0.0f, outline_convex_rounding_mm},
          {outline_size_mm, outline_size_mm, 0.0f},
          {20.0f, outline_size_mm, 0.0f},
          {20.0f, 10.0f, outline_concave_rounding_mm},
          {10.0f, 10.0f, 0.0f},
          {10.0f, outline_size_mm, 0.0f},
          {0.0f, outline_size_mm, 0.0f},
       },
       {
          {5.0f, 15.0f, -5.0f},                                            // left arm
          {15.0f, 20.0f, 5.0f},                                            // the notch between the arms
          {15.0f, 5.0f, -5.0f},                                            // the bar joining the arms
          {25.0f, 35.0f, 5.0f},                                            // above the right arm
          {29.0f, 1.0f, std::sqrt(50.0f) - outline_convex_rounding_mm},    // cut off by the convex fillet
          {19.0f, 11.0f, outline_concave_rounding_mm - std::sqrt(18.0f)},  // filled in by the concave fillet
       }},
      {"leaf",
       {
          {0.0f, 0.0f, 0.0f},
          {20.0f, 2.0f, smooth},
          {34.0f, 14.0f, smooth},
          {36.0f, 30.0f, outline_convex_rounding_mm},
          {20.0f, 26.0f, smooth},
          {14.0f, 20.0f, smooth},
          {6.0f, 18.0f, smooth},
       },
       {
          {20.0f, 2.0f, 0.0f},  // smooth points lie on the outline
          {34.0f, 14.0f, 0.0f},
          {14.0f, 20.0f, 0.0f},
       }},
      // the toy plane's cowling: corners rounded as far as they go leave straight pieces that rounding makes bend
      // ever so slightly, which once flipped the sign of half the plane on the GPU
      {"cowling",
       {
          {0.0f, 0.0f, 0.0f},
          {36.0f, 0.0f, 1.0f},
          {39.0f, 2.5f, 1.5f},
          {39.0f, 6.0f, 1.5f},
          {36.8f, 8.0f, 1.0f},
          {35.6f, 11.0f, 999.0f},
          {31.0f, 18.0f, 999.0f},
          {25.0f, 26.0f, 999.0f},
          {22.5f, 28.5f, 1.5f},
          {0.0f, 28.5f, 0.0f},
       },
       {}},
   };
   const auto& extrude_type = requireType(library, "extrude");
   auto ok = true;
   auto steepest = 0.0f;
   auto largest_difference = 0.0f;
   for (auto& outline : cases)
   {
      for (const auto order : {"one way", "reversed"})
      {
         Scene scene;
         auto object = scene.makeShape(requireType(library, "outline"), requireType(library, "union"));
         object.shape.points = outline.points;
         auto extrude = NodeInstance::fromType(extrude_type);
         setValue(extrude, extrude_type, "height", glm::vec3(outline_height_mm, 0.0f, 0.0f));
         object.modifiers.push_back(extrude);
         scene.insert(object, 0, 0);

         DistanceGrid grid;
         grid.cell_size = 1.0f;
         grid.origin = glm::vec3(-5.0f, -5.0f, 0.5f * outline_height_mm);
         grid.size = glm::ivec3(46, 46, 1);
         if (!sampler.sample(generateSceneCode(scene, library, ParameterBinding::Live), grid, error))
         {
            std::printf("outline: sampling failed:\n%s\n", error.c_str());
            return false;
         }
         const auto at = [&](float x, float y)
         { return grid.at(static_cast<int>(x - grid.origin.x), static_cast<int>(y - grid.origin.y), 0); };
         for (const auto& point : outline.expected)
         {
            const auto distance = at(point.x, point.y);
            if (std::abs(distance - point.distance) > outline_tolerance_mm)
            {
               std::printf(
                  "outline %s (%s): at (%.0f, %.0f) %.3f mm, expected %.3f\n",
                  outline.name,
                  order,
                  point.x,
                  point.y,
                  distance,
                  point.distance
               );
               ok = false;
            }
         }
         // the extrusion's mid height is half its height from the caps, so deeper inside it reads that instead
         const auto pieces = outlinecurve::pieces(outline.points);
         for (int y = 0; y < grid.size.y; ++y)
         {
            for (int x = 0; x < grid.size.x; ++x)
            {
               const glm::vec2 position = glm::vec2(grid.origin) + glm::vec2(x, y) * grid.cell_size;
               const auto expected = std::max(outlinecurve::signedDistance(pieces, position), -0.5f * outline_height_mm);
               largest_difference = std::max(largest_difference, std::abs(grid.at(x, y, 0) - expected));
            }
         }
         for (int y = 0; y < grid.size.y; ++y)
         {
            for (int x = 0; x + 1 < grid.size.x; ++x)
            {
               steepest = std::max(steepest, std::abs(grid.at(x + 1, y, 0) - grid.at(x, y, 0)));
               steepest = std::max(steepest, std::abs(grid.at(y, x + 1, 0) - grid.at(y, x, 0)));
            }
         }
         std::reverse(outline.points.begin(), outline.points.end());
      }
   }
   ok = ok && (steepest <= 1.0f + outline_tolerance_mm) && (largest_difference <= outline_tolerance_mm);
   std::printf(
      "outline: signs and distances %s, steepest change %.4f per mm, largest difference to the editor's outline %.4f mm\n",
      ok ? "right" : "WRONG",
      steepest,
      largest_difference
   );
   return ok;
}

bool checkLibraryCompiles(const NodeLibrary& library)
{
   ViewportRenderer renderer;
   std::string error;
   if (!renderer.initialize(error))
   {
      std::printf("library: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto& union_type = requireType(library, "union");
   auto failed = 0;
   auto count = 0;
   for (const auto kind : {NodeKind::Primitive, NodeKind::Profile})
   {
      for (const auto* type : library.ofKind(kind))
      {
         Scene scene;
         auto object = scene.makeShape(*type, union_type);
         if (kind == NodeKind::Profile)
         {
            object.modifiers.push_back(NodeInstance::fromType(requireType(library, "extrude")));
         }
         scene.insert(object, 0, 0);
         ++count;
         if (!renderer.setScene(generateSceneCode(scene, library, ParameterBinding::Live)))
         {
            ++failed;
            std::printf("library: %s does not compile:\n%s\n", type->id.c_str(), renderer.compileError().c_str());
         }
      }
   }
   {
      NodeLibrary legacy = library;
      auto material = requireType(library, "basic");
      material.code = "Look material(SurfaceInfo info) { return Look (color, roughness, metallic, vec3(0.0)); }";
      legacy.add(material);
      Scene scene;
      auto object = scene.makeShape(requireType(legacy, "sphere"), requireType(legacy, "union"));
      MaterialLayer layer;
      layer.look = NodeInstance::fromType(material);
      object.material.push_back(layer);
      scene.insert(object, 0, 0);
      if (!renderer.setScene(generateSceneCode(scene, legacy, ParameterBinding::Live)))
      {
         std::printf("Legacy material failed: %s\n", renderer.compileError().c_str());
         return false;
      }
   }
   // every material on top of a base, each shown through one of the masks in turn
   const auto materials = library.ofKind(NodeKind::Material);
   const auto masks = library.ofKind(NodeKind::Mask);
   for (std::size_t i = 0; i < std::max(materials.size(), masks.size()); ++i)
   {
      Scene scene;
      auto object = scene.makeShape(requireType(library, "sphere"), union_type);
      object.material = {basicMaterial(library, glm::vec3(0.5f), 0.5f, 0.0f)};
      MaterialLayer layer;
      layer.look = NodeInstance::fromType(*materials[i % materials.size()]);
      layer.mask = NodeInstance::fromType(*masks[i % masks.size()]);
      object.material.push_back(layer);
      scene.insert(object, 0, 0);
      ++count;
      if (!renderer.setScene(generateSceneCode(scene, library, ParameterBinding::Live)))
      {
         ++failed;
         std::printf(
            "library: %s with %s does not compile:\n%s\n",
            layer.look.type_id.c_str(),
            layer.mask.type_id.c_str(),
            renderer.compileError().c_str()
         );
      }
   }
   std::printf("library: %d of %d shapes and materials compile\n", count - failed, count);
   return failed == 0;
}

static bool checkBoundsWorker(const NodeLibrary& library)
{
   CellSamplerCache cache;
   if (!cache.enableWorker())
   {
      return false;
   }
   const auto code = generateSceneCode(Scene(), library, ParameterBinding::Live).code;
   const auto broken = code + "\ninvalid compute shader;\n";
   std::string error;
   // Neither an immediate compiler error nor a ready program should come back from submission.
   if (cache.find(broken, false, error) || !error.empty())
   {
      return false;
   }
   cache.clear();
   if (cache.find(code, false, error) || !error.empty())
   {
      return false;
   }
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      const auto* sampler = cache.find(code, false, error);
      if (!error.empty())
      {
         return false;
      }
      if (cache.find(broken, false, error))
      {
         return false;
      }
      if (sampler && !error.empty())
      {
         return cache.find(code, false, error) == sampler && error.empty();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}

static bool checkCancelledWorker()
{
   // Hold the first request before compilation and undo a replacement before it resumes.
   std::promise<void> entered;
   std::promise<void> resume;
   auto gate = resume.get_future();
   int calls = 0;
   bool skipped = false;
   LatestShaderBuild compiler(
      [&](ProgramBuild& build, const std::string& code)
      {
         if (++calls == 1)
         {
            entered.set_value();
            gate.wait_for(std::chrono::seconds(5));
            build.startCompute({code});
            skipped = !build.isStarted();
            return;
         }
         build.startCompute({code});
      },
      0.0f
   );
   if (!compiler.enableWorker())
   {
      return false;
   }
   const std::string code = "#version 430\nlayout(local_size_x=1) in; void main() {}";
   compiler.request(code);
   compiler.poll();
   if (entered.get_future().wait_for(std::chrono::seconds(5)) != std::future_status::ready)
   {
      resume.set_value();
      return false;
   }
   compiler.request(code + "\n");
   compiler.request(code);
   resume.set_value();
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      if (auto result = compiler.poll())
      {
         return skipped && calls == 2 && result->code == code && result->program.isValid();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}

static bool checkWorker()
{
   const auto caller = std::this_thread::get_id();
   bool on_worker = false;
   LatestShaderBuild compiler(
      [&](ProgramBuild& build, const std::string& code)
      {
         on_worker = std::this_thread::get_id() != caller;
         build.startCompute({code});
      }
   );
   compiler.enableWorker();
   compiler.request(
      "#version 430\nlayout(local_size_x=1) in; uniform int probe; layout(std430,binding=0) buffer B { int value; }; void main() { "
      "value=probe; }"
   );
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
   while (std::chrono::steady_clock::now() < deadline)
   {
      if (auto result = compiler.poll())
      {
         if (!on_worker || !result->program.isValid())
         {
            return false;
         }
         glUseProgram(result->program.id());
         glUseProgram(0);
         return result->program.uniformLocation("probe") >= 0;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   return false;
}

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

   auto ok = checkWorker();
   std::printf("Worker compile %s\n", ok ? "passed" : "failed");
   const bool cancellation = checkCancelledWorker();
   std::printf("Worker cancellation %s\n", cancellation ? "passed" : "failed");
   ok = cancellation && ok;
   const bool bounds_worker = checkBoundsWorker(library);
   std::printf("Bounds worker %s\n", bounds_worker ? "passed" : "failed");
   ok = bounds_worker && ok;
   ok = checkLibraryCompiles(library) && ok;
   ok = checkViewport(test, library, folder) && ok;
   ok = checkGlassGrid(library) && ok;
   ok = checkVolumeSlabs() && ok;
   ok = checkMesh(test, library) && ok;
   ok = checkShadertoy(test, library, folder) && ok;
   ok = checkTwistBounds(test, library) && ok;
   ok = checkCulling(test, library) && ok;
   ok = checkCutterBounds(library) && ok;
   const auto unions = checkUnionBounds(library);
   std::printf("Union bounds %s\n", unions ? "passed" : "failed");
   ok = unions && ok;
   ok = checkMaterialPreview(library, folder) && ok;
   ok = checkOutlineDistances(library) && ok;

   glfwDestroyWindow(window);
   glfwTerminate();
   std::printf("%s\n", ok ? "all checks ran" : "some checks failed");
   return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
