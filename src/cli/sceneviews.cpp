#include "cli/sceneviews.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"
#include "gpu/viewportrenderer.h"
#include "gpu/volumesampler.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace
{
constexpr int rgba_channels = 4;
constexpr float bounds_budget_ms = 30000.0f;    // measure everything in one go; the CLI has no frame to keep fluid
constexpr float fallback_half_size_mm = 50.0f;  // when nothing could be measured (an empty scene or a half space)
constexpr float frame_margin = 1.1f;            // the model fills about 90 % of the image
constexpr float field_of_view_degrees = 35.0f;
constexpr float minimum_radius_mm = 1.0f;
constexpr int coverage_samples = 48;  // per image side
constexpr glm::vec3 three_quarter_direction{0.75f, -1.0f, 0.65f};

constexpr std::array<std::pair<SceneView, const char*>, 4> view_names{{
   {SceneView::Front, "front"},
   {SceneView::Side, "side"},
   {SceneView::Top, "top"},
   {SceneView::ThreeQuarter, "three_quarter"},
}};

struct ViewDirection
{
   glm::vec3 toward_eye;  // from the scene centre to the eye
   glm::vec3 up;
};

ViewDirection directionOf(SceneView view)
{
   switch (view)
   {
      case SceneView::Front:
         return {{0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
      case SceneView::Side:
         return {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
      case SceneView::Top:
         return {{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}};
      case SceneView::ThreeQuarter:
         break;
   }
   return {glm::normalize(three_quarter_direction), {0.0f, 0.0f, 1.0f}};
}

std::array<glm::vec3, 8> cornersOf(const Bounds& bounds)
{
   std::array<glm::vec3, 8> corners;
   for (auto i = 0u; i < corners.size(); ++i)
   {
      corners[i] = glm::vec3(
         ((i & 1u) != 0u) ? bounds.max.x : bounds.min.x,
         ((i & 2u) != 0u) ? bounds.max.y : bounds.min.y,
         ((i & 4u) != 0u) ? bounds.max.z : bounds.min.z
      );
   }
   return corners;
}

// orthographic views fit the box's projection; the perspective view fits the sphere around the box
ViewportCamera frameCamera(SceneView view, const Bounds& bounds)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto radius = std::max(0.5f * glm::length(bounds.max - bounds.min), minimum_radius_mm);
   const auto [toward_eye, up] = directionOf(view);

   ViewportCamera camera;
   if (view == SceneView::ThreeQuarter)
   {
      // the nearest eye that still sees every corner of the box within the field of view
      const auto tangent = std::tan(0.5f * glm::radians(field_of_view_degrees));
      const auto right = glm::normalize(glm::cross(-toward_eye, up));
      const auto image_up = glm::cross(right, -toward_eye);
      auto distance = 0.0f;
      for (const auto& corner : cornersOf(bounds))
      {
         const auto offset = corner - center;
         const auto across = std::max(std::abs(glm::dot(offset, right)), std::abs(glm::dot(offset, image_up)));
         distance = std::max(distance, frame_margin * across / tangent + glm::dot(offset, toward_eye));
      }
      distance = std::max(distance, 2.0f * radius);
      camera.position = center + toward_eye * distance;
      camera.view = glm::lookAt(camera.position, center, up);
      camera.projection =
         glm::perspective(glm::radians(field_of_view_degrees), 1.0f, std::max(1.0f, distance - 2.0f * radius), distance + 2.0f * radius);
      return camera;
   }

   const auto distance = 4.0f * radius;
   camera.orthographic = true;
   camera.position = center + toward_eye * distance;
   camera.view = glm::lookAt(camera.position, center, up);
   auto half_size = 0.0f;
   for (const auto& corner : cornersOf(bounds))
   {
      const auto in_view = glm::vec3(camera.view * glm::vec4(corner, 1.0f));
      half_size = std::max({half_size, std::abs(in_view.x), std::abs(in_view.y)});
   }
   half_size = std::max(half_size, minimum_radius_mm) * frame_margin;
   camera.projection = glm::ortho(-half_size, half_size, -half_size, half_size, 1.0f, distance + 2.0f * radius);
   return camera;
}

// the box around every visible object; objects that could not be measured (half spaces) are left out
std::optional<Bounds> measureScene(const Scene& scene, const NodeLibrary& library, SceneBounds& bounds, std::string& error)
{
   VolumeSampler sampler;
   if (!sampler.initialize(error))
   {
      return std::nullopt;
   }
   bounds.update(scene, library, sampler, bounds_budget_ms);
   if (const auto all = bounds.sceneBounds())
   {
      return all;
   }
   std::optional<Bounds> combined;
   for (const auto& [id, box] : bounds.objectBounds())
   {
      combined = combined ? Bounds{glm::min(combined->min, box.min), glm::max(combined->max, box.max)} : box;
   }
   return combined;
}

float measureCoverage(const ViewportRenderer& renderer, int size)
{
   auto hits = 0;
   for (auto row = 0; row < coverage_samples; ++row)
   {
      for (auto column = 0; column < coverage_samples; ++column)
      {
         const auto x = (column * size + size / 2) / coverage_samples;
         const auto y = (row * size + size / 2) / coverage_samples;
         hits += (renderer.pickObject(x, y) >= 0) ? 1 : 0;
      }
   }
   return static_cast<float>(hits) / static_cast<float>(coverage_samples * coverage_samples);
}

bool writeImage(const std::filesystem::path& path, const ViewportRenderer& renderer, int size)
{
   std::vector<unsigned char> pixels(static_cast<std::size_t>(size * size * rgba_channels));
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glGetTextureImage(renderer.colorTexture(), 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
   for (auto i = 3u; i < pixels.size(); i += rgba_channels)
   {
      pixels[i] = 255;  // the viewport image is opaque; its alpha channel carries nothing
   }
   // GL rows start at the bottom
   stbi_flip_vertically_on_write(1);
   return stbi_write_png(path.string().c_str(), size, size, rgba_channels, pixels.data(), size * rgba_channels) != 0;
}
}  // namespace

std::optional<SceneView> sceneViewFromName(std::string_view name)
{
   for (const auto& [view, view_name] : view_names)
   {
      if (name == view_name)
      {
         return view;
      }
   }
   return std::nullopt;
}

const char* sceneViewName(SceneView view)
{
   for (const auto& [candidate, view_name] : view_names)
   {
      if (candidate == view)
      {
         return view_name;
      }
   }
   return "view";
}

bool renderSceneViews(
   const Scene& scene,
   const NodeLibrary& library,
   const SceneRenderOptions& options,
   SceneRenderResult& result,
   std::string& error
)
{
   SceneBounds bounds;
   result.bounds = measureScene(scene, library, bounds, error);
   if (!error.empty())
   {
      return false;
   }
   const auto framed = result.bounds.value_or(Bounds{glm::vec3(-fallback_half_size_mm), glm::vec3(fallback_half_size_mm)});

   ViewportRenderer renderer;
   if (!renderer.initialize(error))
   {
      return false;
   }
   const auto generated = generateSceneCode(scene, library, ParameterBinding::Live, &bounds.objectBounds());
   result.generator_messages = generated.errors;
   if (!renderer.setScene(generated))
   {
      error = "the scene shader does not compile:\n" + renderer.compileError();
      return false;
   }

   std::error_code folder_error;
   std::filesystem::create_directories(options.folder, folder_error);
   if (folder_error)
   {
      error = "cannot create " + options.folder.string() + ": " + folder_error.message();
      return false;
   }
   ViewportSettings settings;
   settings.show_grid = options.show_grid;
   for (const auto view : options.views)
   {
      renderer.render(options.size, options.size, frameCamera(view, framed), settings);
      RenderedView rendered;
      rendered.view = view;
      rendered.path = options.folder / (options.file_prefix + "_" + sceneViewName(view) + ".png");
      rendered.coverage = measureCoverage(renderer, options.size);
      if (!writeImage(rendered.path, renderer, options.size))
      {
         error = "cannot write " + rendered.path.string();
         return false;
      }
      result.views.push_back(rendered);
   }
   return true;
}
