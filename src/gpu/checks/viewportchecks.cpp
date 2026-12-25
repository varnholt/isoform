#include "gpu/checks/viewportchecks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/bmpwriter.h"
#include "core/retopology.h"
#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/texturepixels.h"
#include "gpu/viewportrenderer.h"

namespace gpucheck
{
namespace
{
constexpr float reduced_resolution_scale = 0.5f;
constexpr float orthographic_distance_mm = 1000.0f;
constexpr float orthographic_half_height_mm = 40.0f;
}  // namespace

bool checkViewport(const CheckContext& context)
{
   const auto& test = context.test;
   const auto& library = context.library;
   const auto& folder = context.folder;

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
   const auto original = readTextureRgba(renderer.colorTexture(), image_width, image_height);
   writeBmp(image_path, image_width, image_height, original, rgba_channels);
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
      return readTextureRgba(renderer.colorTexture(), image_width, image_height);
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
   if (readTextureRgba(renderer.colorTexture(), image_width, image_height) != original || !renderer.requestScene(empty, true) ||
       renderer.sceneBuildProgress().building || !renderer.requestScene(regenerated, true) || renderer.sceneBuildProgress().building)
   {
      std::printf("viewport: cached shader or live parameters were not restored\n");
      return false;
   }
   std::printf("viewport: shader cache restored scene and live parameters\n");

   settings.resolution_scale = reduced_resolution_scale;
   renderer.render(image_width, image_height, camera, settings);
   const auto reduced_path = folder / "gpu_check_viewport_half.bmp";
   writeBmp(reduced_path, image_width, image_height, readTextureRgba(renderer.colorTexture(), image_width, image_height), rgba_channels);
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
   writeBmp(front_path, image_width, image_height, readTextureRgba(renderer.colorTexture(), image_width, image_height), rgba_channels);
   std::printf("viewport: wrote %s (orthographic front, drawn with the last good shader)\n", front_path.string().c_str());
   return true;
}

// A program the driver compiled wrongly shades the model with invalid numbers and the GL says nothing. The renderer
// counts such pixels: none for a sound scene, every model pixel when the surface colour is made NaN on purpose.
bool checkShadingFailures(const CheckContext& context)
{
   ViewportRenderer renderer;
   std::string error;
   if (!renderer.initialize(error))
   {
      std::printf("shading failures: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto camera = makeCamera();
   const ViewportSettings settings;
   auto failuresOf = [&](const GeneratedScene& scene) -> std::optional<float>
   {
      if (!renderer.setScene(scene))
      {
         std::printf("shading failures: scene shader failed:\n%s\n", renderer.compileError().c_str());
         return std::nullopt;
      }
      renderer.render(image_width, image_height, camera, settings);
      // the count read without waiting, once the GPU is done, matches the one read by waiting
      glFinish();
      const auto unwaited = renderer.pollShadingFailures(false);
      const auto waited = renderer.pollShadingFailures(true);
      if (!unwaited || !waited || (std::abs(*unwaited - *waited) > 1e-6f))
      {
         std::printf("shading failures: %.4f without waiting, %.4f waiting\n", unwaited.value_or(-1.0f), waited.value_or(-1.0f));
         return std::nullopt;
      }
      return waited;
   };

   auto scene = generateSceneCode(context.test.scene, context.library, ParameterBinding::Live);
   const auto sound = failuresOf(scene);
   // log of a negative number is NaN, which the compiler cannot fold away because it depends on the point
   const std::string entry = "Surface mapSurface(vec3 p)";
   scene.code.replace(scene.code.find(entry), entry.size(), "Surface mapSoundSurface(vec3 p)");
   scene.code +=
      "\nSurface mapSurface(vec3 p)\n{\n   Surface s = mapSoundSurface(p);\n   s.color = vec3(log(-1.0 - abs(p.x)));\n"
      "   return s;\n}\n";
   const auto broken = failuresOf(scene);
   // the test scene covers far more of the image than the share that counts as broken
   const bool ok = sound && (*sound <= broken_shading_share) && broken && (*broken > broken_shading_share);
   std::printf(
      "Shading failures %s: %.4f of the pixels in the sound scene, %.4f with NaN colours\n",
      ok ? "passed" : "failed",
      sound.value_or(-1.0f),
      broken.value_or(-1.0f)
   );
   return ok;
}

// A ray can leave glass through the back of an opaque part touching it.
// Toggle the grid at the central pixel to distinguish transmission from a leak.
bool checkGlassGrid(const CheckContext& context)
{
   const auto& library = context.library;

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
      const auto pixels = readTextureRgba(renderer.colorTexture(), size, size);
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
   const auto uncovered = readTextureRgba(renderer.colorTexture(), size, size);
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
         const auto off = readTextureRgba(renderer.colorTexture(), size, size);
         settings.show_grid = true;
         renderer.render(size, size, camera, settings);
         const auto on = readTextureRgba(renderer.colorTexture(), size, size);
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

bool checkLibraryCompiles(const CheckContext& context)
{
   const auto& library = context.library;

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
}  // namespace gpucheck
