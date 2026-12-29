#include "gpu/checks/materialchecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "core/bmpwriter.h"
#include "core/embeddedfiles.h"
#include "core/partsearch.h"
#include "core/shadergenerator.h"
#include "core/shadertoyexport.h"
#include "core/surfacemap.h"
#include "gpu/gl.h"
#include "gpu/materialpreview.h"
#include "gpu/partpreview.h"
#include "gpu/shaderprogram.h"
#include "gpu/surfacesampler.h"
#include "gpu/texturepixels.h"

namespace gpucheck
{
bool checkShadertoy(const CheckContext& context)
{
   const auto& test = context.test;
   const auto& library = context.library;
   const auto& folder = context.folder;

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
   writeBmp(image_path, image_width, image_height, readTextureRgba(texture, image_width, image_height), rgba_channels);
   std::printf("shadertoy: wrote %s\n", image_path.string().c_str());

   glDeleteVertexArrays(1, &vertex_array);
   glDeleteFramebuffers(1, &framebuffer);
   glDeleteTextures(1, &texture);
   return true;
}

bool checkMaterialPreview(const CheckContext& context)
{
   const auto& library = context.library;
   const auto& folder = context.folder;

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
   const auto pixels = readTextureRgba(texture, size, size);
   if (preview.render(library, "metal", size) != texture || readTextureRgba(texture, size, size) != pixels)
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
   const auto first = readTextureRgba(red, 320, 320);
   layers.push_back(basicMaterial(library, glm::vec3(0, 1, 0), 0.5f, 0.f));
   const auto green = renderLive();
   if (!green)
   {
      return false;
   }
   const auto second = readTextureRgba(green, 320, 320);
   const int mid = (160 * 320 + 160) * 4;
   if (first[mid] <= first[mid + 1] || second[mid] >= second[mid + 1])
   {
      return false;
   }
   layers.back().amount = 0;
   const auto updated = renderLive();
   if (!updated || readTextureRgba(updated, 320, 320) != first)
   {
      return false;
   }
   const auto rotated = live.poll(1, 0.2f).value_or(0);
   if (!rotated || readTextureRgba(rotated, 320, 320) == first)
   {
      return false;
   }
   std::printf("Live material layers and rotation passed\n");
   writeBmp(folder / "gpu_check_material.bmp", size, size, pixels, rgba_channels);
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
bool checkPartPictures(const CheckContext& context)
{
   constexpr int size = PartPreview::pixels;
   constexpr int min_difference = 10;
   constexpr int min_extent = size * 7 / 10;
   PartPreview preview;
   std::string error;
   if (!preview.initialize({}, error))
   {
      std::printf("  initialize failed:\n%s\n", error.c_str());
      return false;
   }
   bool ok = true;
   for (const auto& match : partsearch::find(context.library, ""))
   {
      const auto& part = *match.part;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
      auto ready = preview.poll(context.library, part);
      while (!ready && (std::chrono::steady_clock::now() < deadline))
      {
         std::this_thread::sleep_for(std::chrono::milliseconds(2));
         ready = preview.poll(context.library, part);
      }
      if (ready.value_or(0) == 0)
      {
         std::printf("  %s did not render\n", part.id.c_str());
         ok = false;
         continue;
      }
      const auto pixels = readTextureRgba(*ready, size, size);
      writeBmp(context.folder / ("gpu_check_part_" + part.id + ".bmp"), size, size, pixels, rgba_channels);
      // the part is what differs from the background at the start of its row
      glm::ivec2 low(size);
      glm::ivec2 high(-1);
      for (int y = 0; y < size; ++y)
      {
         const auto* row = &pixels[static_cast<std::size_t>(y * size * rgba_channels)];
         for (int x = 0; x < size; ++x)
         {
            int difference = 0;
            for (int channel = 0; channel < 3; ++channel)
            {
               difference = std::max(difference, std::abs(row[x * rgba_channels + channel] - row[channel]));
            }
            if (difference >= min_difference)
            {
               low = glm::min(low, glm::ivec2(x, y));
               high = glm::max(high, glm::ivec2(x, y));
            }
         }
      }
      const auto extent = high - low + 1;
      const bool inside = (low.x > 0) && (low.y > 0) && (high.x < size - 1) && (high.y < size - 1);
      const bool framed = inside && (std::max(extent.x, extent.y) >= min_extent);
      std::printf("  %s: %d x %d of %d pixels%s\n", part.id.c_str(), extent.x, extent.y, size, framed ? "" : ", badly framed");
      ok = ok && framed;
   }
   return ok;
}

bool checkSurfacePartFixes(const CheckContext& context)
{
   const auto& library = context.library;
   Scene scene;
   const int id = scene.insert(scene.makeShape(requireType(library, "sphere"), requireType(library, "union")), scene.root().id, 0);
   SceneObject& sphere = *scene.find(id);
   sphere.modifiers = {NodeInstance::fromType(requireType(library, surfacemap::node_id))};

   SurfaceSampler sampler;
   const auto coordinatesAt = [&](glm::vec3 point, SurfaceSample& found)
   {
      std::vector<SurfaceSample> samples;
      std::string error;
      const auto code = generateSurfaceCheckCode(scene, library);
      if (!code.errors.empty() || !sampler.sample(code, {point}, {glm::normalize(point)}, 1.0f, 1.0f, samples, error))
      {
         std::printf("  sampling failed: %s\n", error.c_str());
         return false;
      }
      found = samples.front();
      return true;
   };
   // the checker look: colour (around, along, part + 1), metallic the part's length
   const glm::vec3 point = glm::normalize(glm::vec3(0.6f, -0.3f, -0.5f)) * 10.0f;
   SurfaceSample plain;
   SurfaceSample fixed;
   SurfacePartFix& fix = surfacemap::partFix(sphere.modifiers.front(), 0);
   fix.from_other_end = true;
   fix.seam_turn_degrees = 90.0f;
   if (!coordinatesAt(point, fixed))
   {
      return false;
   }
   sphere.modifiers.front().part_fixes.clear();
   if (!coordinatesAt(point, plain))
   {
      return false;
   }
   constexpr float tolerance = 1.0e-3f;
   const float expected_around = std::fmod(1.0f - plain.color.x + 0.25f, 1.0f);
   const bool along_ok = std::abs(fixed.color.y - (plain.metallic - plain.color.y)) < tolerance * plain.metallic;
   const bool around_ok = std::abs(fixed.color.x - expected_around) < tolerance;
   std::printf(
      "  along %.3f -> %.3f of %.3f mm, around %.4f -> %.4f (expected %.4f)\n",
      plain.color.y,
      fixed.color.y,
      plain.metallic,
      plain.color.x,
      fixed.color.x,
      expected_around
   );
   return along_ok && around_ok && (plain.metallic > 0.0f);
}

bool checkDecalBake(const CheckContext& context)
{
   const auto& library = context.library;
   Scene scene;
   const int id = scene.insert(scene.makeShape(requireType(library, "sphere"), requireType(library, "union")), scene.root().id, 0);
   SceneObject& sphere = *scene.find(id);
   sphere.modifiers = {NodeInstance::fromType(requireType(library, surfacemap::node_id))};
   MaterialLayer base;
   base.setLook(requireType(library, "basic"), library);
   MaterialLayer decal;
   decal.look = base.look;
   // a pure red 2 x 2 BMP sticker, 10 mm wide, on the front of the sphere
   // a header and two rows of two red pixels (blue, green, red) padded to four bytes
   std::string bmp = {'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0};
   bmp.resize(54, '\0');
   for (int row = 0; row < 2; ++row)
   {
      bmp += std::string{0, 0, '\xff', 0, 0, '\xff', 0, 0};
   }
   decal.image.bytes = std::make_shared<const std::string>(std::move(bmp));
   decal.image.projection = image_projection_surface;
   decal.image.repeat = false;
   decal.image.width = 10.0f;
   sphere.material = {base, decal};

   // sample the colour all over the sphere as the asset export's bake does: from the part's own code
   std::vector<glm::vec3> points;
   std::vector<glm::vec3> normals;
   constexpr int count = 4000;
   const float golden_angle = 3.14159265f * (3.0f - std::sqrt(5.0f));
   for (int i = 0; i < count; ++i)
   {
      const float z = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / count;
      const float ring = std::sqrt(1.0f - z * z);
      const glm::vec3 normal(ring * std::cos(golden_angle * i), ring * std::sin(golden_angle * i), z);
      normals.push_back(normal);
      points.push_back(normal * 10.0f);
   }
   SurfaceSampler sampler;
   std::vector<SurfaceSample> samples;
   std::string error;
   const auto code = generateObjectCode(scene, library, id);
   if (!code.errors.empty() || !sampler.sample(code, points, normals, 1.0f, 1.0f, samples, error))
   {
      std::printf("  sampling failed: %s\n", code.errors.empty() ? error.c_str() : code.errors.front().c_str());
      return false;
   }
   // before the pictures were bound, the sticker area baked black
   const auto red = std::ranges::count_if(samples, [](const auto& s) { return s.color.r > 0.5f && s.color.g < 0.2f && s.color.b < 0.2f; });
   const auto black = std::ranges::count_if(samples, [](const auto& s) { return glm::all(glm::lessThan(s.color, glm::vec3(0.05f))); });
   std::printf(
      "  %zu of %d samples show the red sticker, %zu are black\n", static_cast<std::size_t>(red), count, static_cast<std::size_t>(black)
   );
   return (red > 0) && (black == 0);
}
}  // namespace gpucheck
