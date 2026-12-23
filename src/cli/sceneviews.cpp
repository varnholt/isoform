#include "cli/sceneviews.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"
#include "gpu/viewportrenderer.h"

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
constexpr float fallback_half_size_mm = 50.0f;  // when nothing could be measured (an empty scene or a half space)
constexpr float frame_margin = 1.04f;           // a thin border around the model's box
constexpr float max_aspect = 4.0f;              // images of long, thin models stay at most this much wider than tall
constexpr float field_of_view_degrees = 35.0f;
constexpr float minimum_radius_mm = 1.0f;
constexpr int coverage_samples = 48;  // per image side
constexpr int fit_samples = 96;       // per image side, to find the part of the first picture the model covers
constexpr int fit_passes = 2;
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

/// a camera with the image size that fits it
struct FramedView
{
   ViewportCamera camera;
   int width = 0;
   int height = 0;
};

// Each view fits the box tightly: the image takes the aspect of the box as seen from that side (its longer side is
// `size` pixels), orthographic views fit the box's projection, the perspective view moves in until a corner touches.
FramedView frameView(SceneView view, const Bounds& bounds, int size)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto radius = std::max(0.5f * glm::length(bounds.max - bounds.min), minimum_radius_mm);
   const auto [toward_eye, up] = directionOf(view);
   const auto right = glm::normalize(glm::cross(-toward_eye, up));
   const auto image_up = glm::cross(right, -toward_eye);

   // half the box's extent across and up the image, seen straight along the view direction
   auto half_across = minimum_radius_mm;
   auto half_up = minimum_radius_mm;
   for (const auto& corner : cornersOf(bounds))
   {
      half_across = std::max(half_across, std::abs(glm::dot(corner - center, right)));
      half_up = std::max(half_up, std::abs(glm::dot(corner - center, image_up)));
   }
   const auto aspect = std::clamp(half_across / half_up, 1.0f / max_aspect, max_aspect);

   FramedView framed;
   framed.width = std::max(1, static_cast<int>(std::lround(size * std::min(aspect, 1.0f))));
   framed.height = std::max(1, static_cast<int>(std::lround(size / std::max(aspect, 1.0f))));
   auto& camera = framed.camera;
   if (view == SceneView::ThreeQuarter)
   {
      // the nearest eye that still sees every corner of the box within the field of view
      const auto tangent = std::tan(0.5f * glm::radians(field_of_view_degrees));
      auto distance = 0.0f;
      for (const auto& corner : cornersOf(bounds))
      {
         const auto offset = corner - center;
         const auto needed =
            std::max(std::abs(glm::dot(offset, right)) / (tangent * aspect), std::abs(glm::dot(offset, image_up)) / tangent);
         distance = std::max(distance, frame_margin * needed + glm::dot(offset, toward_eye));
      }
      camera.position = center + toward_eye * distance;
      camera.view = glm::lookAt(camera.position, center, up);
      camera.projection =
         glm::perspective(glm::radians(field_of_view_degrees), aspect, std::max(minimum_radius_mm, distance - radius), distance + radius);
      return framed;
   }

   const auto distance = 2.0f * radius;
   const auto half_height = std::max(half_up, half_across / aspect) * frame_margin;
   const auto half_width = half_height * aspect;
   camera.orthographic = true;
   camera.position = center + toward_eye * distance;
   camera.view = glm::lookAt(camera.position, center, up);
   camera.projection = glm::ortho(-half_width, half_width, -half_height, half_height, minimum_radius_mm, distance + radius);
   return framed;
}

/// the part of the image the model covers, in normalized device coordinates (-1..1), from a grid of pick samples
struct ImageRect
{
   glm::vec2 min{1.0f};
   glm::vec2 max{-1.0f};
};

std::optional<ImageRect> coveredRect(const ViewportRenderer& renderer, int width, int height)
{
   ImageRect rect;
   auto any = false;
   for (auto row = 0; row < fit_samples; ++row)
   {
      for (auto column = 0; column < fit_samples; ++column)
      {
         const auto x = (column * width + width / 2) / fit_samples;
         const auto y = (row * height + height / 2) / fit_samples;
         if (renderer.pickObject(x, y) < 0)
         {
            continue;
         }
         // the whole sample cell counts, so a part between two samples is not cut off; picking counts rows from
         // the top, device coordinates from the bottom
         const glm::vec2 cell_min{static_cast<float>(column) / fit_samples, 1.0f - static_cast<float>(row + 1) / fit_samples};
         const auto cell_max = cell_min + 1.0f / fit_samples;
         rect.min = glm::min(rect.min, cell_min * 2.0f - 1.0f);
         rect.max = glm::max(rect.max, cell_max * 2.0f - 1.0f);
         any = true;
      }
   }
   return any ? std::optional<ImageRect>(rect) : std::nullopt;
}

// Moves and resizes a framed view so the part of the image the model covers fills it with a thin margin; the box
// alone frames loosely, since the model rarely reaches the corners of its box.
FramedView refit(const FramedView& framed, const ImageRect& rect, int size)
{
   const auto camera_to_world = glm::inverse(framed.camera.view);
   const glm::vec3 right(camera_to_world[0]);
   const glm::vec3 up(camera_to_world[1]);
   const glm::vec3 toward_eye(camera_to_world[2]);
   const auto center_ndc = 0.5f * (rect.min + rect.max);
   const auto half_ndc = glm::max(0.5f * (rect.max - rect.min), glm::vec2(1.0f / fit_samples));
   const auto old_aspect = static_cast<float>(framed.width) / static_cast<float>(framed.height);
   const auto aspect = std::clamp(old_aspect * half_ndc.x / half_ndc.y, 1.0f / max_aspect, max_aspect);

   FramedView result;
   result.width = std::max(1, static_cast<int>(std::lround(size * std::min(aspect, 1.0f))));
   result.height = std::max(1, static_cast<int>(std::lround(size / std::max(aspect, 1.0f))));
   auto& camera = result.camera;
   camera.orthographic = framed.camera.orthographic;
   const auto& projection = framed.camera.projection;
   if (framed.camera.orthographic)
   {
      // world size of the old half image, from the projection's scale
      const glm::vec2 old_half{1.0f / projection[0][0], 1.0f / projection[1][1]};
      const auto shift = center_ndc * old_half;
      const auto half_height = std::max(half_ndc.y * old_half.y, half_ndc.x * old_half.x / aspect) * frame_margin;
      const auto half_width = half_height * aspect;
      camera.position = framed.camera.position + right * shift.x + up * shift.y;
      camera.view = glm::lookAt(camera.position, camera.position - toward_eye, up);
      const auto near_plane = (projection[3][2] + 1.0f) / projection[2][2];
      const auto far_plane = (projection[3][2] - 1.0f) / projection[2][2];
      camera.projection = glm::ortho(-half_width, half_width, -half_height, half_height, near_plane, far_plane);
      return result;
   }

   // perspective: crop the same view to the covered part with an off-centre frustum, which keeps the picture's
   // perspective exactly (moving the eye closer would grow near parts faster than far ones)
   const auto near_plane = projection[3][2] / (projection[2][2] - 1.0f);
   const auto far_plane = projection[3][2] / (projection[2][2] + 1.0f);
   const glm::vec2 tangent{1.0f / projection[0][0], 1.0f / projection[1][1]};
   const glm::vec2 offset{projection[2][0], projection[2][1]};  // of an already cropped frustum
   // the covered part in tangents of the view angle, so cropping again stays exact
   const auto lo = (rect.min + offset) * tangent;
   const auto hi = (rect.max + offset) * tangent;
   const auto middle = 0.5f * (lo + hi);
   auto half = 0.5f * (hi - lo) * frame_margin;
   half.x = std::max(half.x, half.y / max_aspect);
   half.y = std::max(half.y, half.x / max_aspect);
   const auto cropped_aspect = half.x / half.y;
   result.width = std::max(1, static_cast<int>(std::lround(size * std::min(cropped_aspect, 1.0f))));
   result.height = std::max(1, static_cast<int>(std::lround(size / std::max(cropped_aspect, 1.0f))));
   camera.position = framed.camera.position;
   camera.view = framed.camera.view;
   camera.projection = glm::frustum(
      near_plane * (middle.x - half.x),
      near_plane * (middle.x + half.x),
      near_plane * (middle.y - half.y),
      near_plane * (middle.y + half.y),
      near_plane,
      far_plane
   );
   return result;
}

// the box around every visible object; objects that could not be measured (half spaces) are left out
std::optional<Bounds> measureScene(const Scene& scene, const NodeLibrary& library, SceneBounds& bounds, std::string& error)
{
   if (!loadGlFunctions(error))
   {
      error = "OpenGL functions missing: " + error;
      return std::nullopt;
   }
   bounds.measureAll(scene, library);
   return bounds.sceneBounds();
}

float measureCoverage(const ViewportRenderer& renderer, int width, int height)
{
   auto hits = 0;
   for (auto row = 0; row < coverage_samples; ++row)
   {
      for (auto column = 0; column < coverage_samples; ++column)
      {
         const auto x = (column * width + width / 2) / coverage_samples;
         const auto y = (row * height + height / 2) / coverage_samples;
         hits += (renderer.pickObject(x, y) >= 0) ? 1 : 0;
      }
   }
   return static_cast<float>(hits) / static_cast<float>(coverage_samples * coverage_samples);
}

bool writeImage(const std::filesystem::path& path, const ViewportRenderer& renderer, int width, int height)
{
   std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * rgba_channels));
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glGetTextureImage(renderer.colorTexture(), 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
   for (auto i = 3u; i < pixels.size(); i += rgba_channels)
   {
      pixels[i] = 255;  // the viewport image is opaque; its alpha channel carries nothing
   }
   // GL rows start at the bottom
   stbi_flip_vertically_on_write(1);
   return stbi_write_png(path.string().c_str(), width, height, rgba_channels, pixels.data(), width * rgba_channels) != 0;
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
   result.generator_messages.insert(result.generator_messages.end(), generated.warnings.begin(), generated.warnings.end());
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
      auto framed_view = frameView(view, framed, options.size);
      renderer.render(framed_view.width, framed_view.height, framed_view.camera, settings);
      for (auto pass = 0; pass < fit_passes; ++pass)
      {
         const auto rect = coveredRect(renderer, framed_view.width, framed_view.height);
         if (!rect)
         {
            break;
         }
         framed_view = refit(framed_view, *rect, options.size);
         renderer.render(framed_view.width, framed_view.height, framed_view.camera, settings);
      }
      while (renderer.isRefining())
      {
         renderer.render(framed_view.width, framed_view.height, framed_view.camera, settings);
      }
      if (glGetGraphicsResetStatus() != GL_NO_ERROR)
      {
         error = std::string("the graphics driver was reset while drawing the ") + sceneViewName(view) +
                 " view, which happens when the GPU is busy with one frame for too long";
         return false;
      }
      const auto width = framed_view.width;
      const auto height = framed_view.height;
      RenderedView rendered;
      rendered.view = view;
      rendered.path = options.folder / (options.file_prefix + "_" + sceneViewName(view) + ".png");
      rendered.coverage = measureCoverage(renderer, width, height);
      if (!writeImage(rendered.path, renderer, width, height))
      {
         error = "cannot write " + rendered.path.string();
         return false;
      }
      // The image is written first, so the broken picture can be looked at.
      if (const auto share = renderer.pollShadingFailures(true).value_or(0.0f); share > broken_shading_share)
      {
         error = std::string("the ") + sceneViewName(view) + " view is wrong: the shading of " +
                 std::to_string(std::lround(share * 100.0f)) + "% of its pixels came out as invalid numbers (magenta in " +
                 rendered.path.generic_string() +
                 "). The graphics driver compiled the scene's shader incorrectly, which happens with very large scenes.";
         return false;
      }
      if (result.bounds && (rendered.coverage <= 0.0f))
      {
         error = std::string("the ") + sceneViewName(view) +
                 " view is wrong: it frames the model's measured box but hits no surface in it (see " + rendered.path.generic_string() +
                 "). The graphics driver compiled the scene's shader incorrectly.";
         return false;
      }
      result.views.push_back(rendered);
   }
   return true;
}
