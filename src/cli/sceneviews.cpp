#include "cli/sceneviews.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

#include "core/animation.h"
#include "core/shadergenerator.h"
#include "core/surfacecheck.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"
#include "gpu/texturepixels.h"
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
constexpr int coverage_samples = 48;    // per image side
constexpr int cost_sample_spacing = 4;  // every 4th pixel in x and y counts the cost per part: enough, and quick
constexpr int fit_samples = 96;         // per image side, to find the part of the first picture the model covers
constexpr int fit_passes = 2;
constexpr float full_turn_degrees = 360.0f;
constexpr glm::vec3 three_quarter_direction{0.75f, -1.0f, 0.65f};
constexpr glm::vec3 up_axis{0.0f, 0.0f, 1.0f};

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

// the three-quarter direction, turned about the vertical axis by `yaw_degrees` and raised to `pitch_degrees` when given
ViewDirection threeQuarterDirection(const SceneRenderOptions& options)
{
   const auto start = glm::normalize(three_quarter_direction);
   const auto pitch = options.pitch_degrees ? glm::radians(*options.pitch_degrees) : std::asin(start.z);
   const auto heading = std::atan2(start.y, start.x) + glm::radians(options.yaw_degrees);
   const auto across = std::cos(pitch);
   return {{across * std::cos(heading), across * std::sin(heading), std::sin(pitch)}, up_axis};
}

ViewDirection directionOf(SceneView view, const SceneRenderOptions& options)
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
   return threeQuarterDirection(options);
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
   std::vector<cameraguides::Stroke> guides;  // drawn on a copy of the picture
};

FramedView placeCamera(const ShotCamera& free, int width)
{
   constexpr float near_mm = 20.0f;
   constexpr float far_mm = 400000.0f;
   FramedView framed;
   framed.width = width;
   framed.height = static_cast<int>(std::lround(static_cast<float>(width) / shot_aspect));
   const auto forward = glm::normalize(free.target - free.eye);
   const auto up = glm::vec3(glm::rotate(glm::mat4(1.0f), glm::radians(free.roll_degrees), forward) * glm::vec4(up_axis, 0.0f));
   framed.camera.position = free.eye;
   framed.camera.view = glm::lookAt(free.eye, free.target, up);
   const auto vertical = 2.0f * std::atan(std::tan(0.5f * glm::radians(free.horizontal_degrees)) / shot_aspect);
   framed.camera.projection = glm::perspective(vertical, shot_aspect, near_mm, far_mm);
   return framed;
}

// the three-quarter view turned about the vertical axis by `degrees`, for a turntable
ViewDirection orbitDirection(const ViewDirection& start_direction, float degrees)
{
   const auto start = start_direction.toward_eye;
   const auto turn = glm::radians(degrees);
   const auto cosine = std::cos(turn);
   const auto sine = std::sin(turn);
   return {{(start.x * cosine) - (start.y * sine), (start.x * sine) + (start.y * cosine), start.z}, up_axis};
}

/// a view direction's image axes
struct ImageAxes
{
   glm::vec3 right;
   glm::vec3 up;
};

ImageAxes imageAxesOf(const ViewDirection& direction)
{
   const auto right = glm::normalize(glm::cross(-direction.toward_eye, direction.up));
   return {right, glm::cross(right, -direction.toward_eye)};
}

// half the box's extent across (x) and up (y) the image, seen straight along the direction
glm::vec2 boxHalfExtent(const ViewDirection& direction, const Bounds& bounds)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto [right, up] = imageAxesOf(direction);
   glm::vec2 half{minimum_radius_mm};
   for (const auto& corner : cornersOf(bounds))
   {
      half.x = std::max(half.x, std::abs(glm::dot(corner - center, right)));
      half.y = std::max(half.y, std::abs(glm::dot(corner - center, up)));
   }
   return half;
}

float aspectOf(const glm::vec2& half_extent)
{
   return std::clamp(half_extent.x / half_extent.y, 1.0f / max_aspect, max_aspect);
}

// the nearest eye distance from the box centre that still sees every corner of the box within the field of view
float perspectiveDistance(const ViewDirection& direction, const Bounds& bounds, float aspect)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto [right, up] = imageAxesOf(direction);
   const auto tangent = std::tan(0.5f * glm::radians(field_of_view_degrees));
   auto distance = 0.0f;
   for (const auto& corner : cornersOf(bounds))
   {
      const auto offset = corner - center;
      const auto needed = std::max(std::abs(glm::dot(offset, right)) / (tangent * aspect), std::abs(glm::dot(offset, up)) / tangent);
      distance = std::max(distance, frame_margin * needed + glm::dot(offset, direction.toward_eye));
   }
   return distance;
}

// How far the picture has to look towards the eye from the box centre. A given frame box may be smaller than the model:
// a near plane that only cleared the box would cut the model open, and path traced rays would start inside it.
float reachTowardEye(const ViewDirection& direction, const Bounds& bounds, const Bounds& model)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   auto reach = std::max(0.5f * glm::length(bounds.max - bounds.min), minimum_radius_mm);
   for (const auto& corner : cornersOf(model))
   {
      reach = std::max(reach, glm::dot(corner - center, direction.toward_eye));
   }
   return reach;
}

FramedView
perspectiveView(const ViewDirection& direction, const Bounds& bounds, const Bounds& model, float aspect, float distance, int size)
{
   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto radius = std::max(0.5f * glm::length(bounds.max - bounds.min), minimum_radius_mm);
   FramedView framed;
   framed.width = std::max(1, static_cast<int>(std::lround(size * std::min(aspect, 1.0f))));
   framed.height = std::max(1, static_cast<int>(std::lround(size / std::max(aspect, 1.0f))));
   auto& camera = framed.camera;
   camera.position = center + direction.toward_eye * distance;
   camera.view = glm::lookAt(camera.position, center, direction.up);
   const auto near_plane = std::max(minimum_radius_mm, distance - reachTowardEye(direction, bounds, model));
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), aspect, near_plane, distance + radius);
   return framed;
}

// Each view fits the box tightly: the image takes the aspect of the box as seen from that side (its longer side is
// `size` pixels), orthographic views fit the box's projection, the perspective view moves in until a corner touches.
FramedView frameView(SceneView view, const SceneRenderOptions& options, const Bounds& bounds, const Bounds& model)
{
   const auto size = options.size;
   const auto direction = directionOf(view, options);
   const auto half_extent = boxHalfExtent(direction, bounds);
   const auto aspect = aspectOf(half_extent);
   if (view == SceneView::ThreeQuarter)
   {
      return perspectiveView(direction, bounds, model, aspect, perspectiveDistance(direction, bounds, aspect), size);
   }

   const auto center = 0.5f * (bounds.min + bounds.max);
   const auto radius = std::max(0.5f * glm::length(bounds.max - bounds.min), minimum_radius_mm);
   FramedView framed;
   framed.width = std::max(1, static_cast<int>(std::lround(size * std::min(aspect, 1.0f))));
   framed.height = std::max(1, static_cast<int>(std::lround(size / std::max(aspect, 1.0f))));
   auto& camera = framed.camera;
   const auto distance = std::max(2.0f * radius, reachTowardEye(direction, bounds, model) + minimum_radius_mm);
   const auto half_height = std::max(half_extent.y, half_extent.x / aspect) * frame_margin;
   const auto half_width = half_height * aspect;
   camera.orthographic = true;
   camera.position = center + direction.toward_eye * distance;
   camera.view = glm::lookAt(camera.position, center, direction.up);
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

// averages each kind of scene evaluation and part computation over the model's pixels, from a grid of samples; one
// frame per kind
void measureStageCosts(ViewportRenderer& renderer, const FramedView& framed, ViewportSettings settings, ViewCost& cost)
{
   for (auto stage = 0; stage < static_cast<int>(cost.evaluations.size()); ++stage)
   {
      settings.cost_stage = stage;
      renderer.render(framed.width, framed.height, framed.camera, settings);
      auto evaluations = 0.0;
      auto parts = 0.0;
      auto hits = 0;
      for (auto row = 0; row < coverage_samples; ++row)
      {
         for (auto column = 0; column < coverage_samples; ++column)
         {
            const auto x = (column * framed.width + framed.width / 2) / coverage_samples;
            const auto y = (row * framed.height + framed.height / 2) / coverage_samples;
            if (renderer.pickObject(x, y) >= 0)
            {
               evaluations += renderer.pickCost(x, y);
               parts += renderer.pickPartCost(x, y);
               ++hits;
            }
         }
      }
      const auto index = static_cast<std::size_t>(stage);
      cost.evaluations.at(index) = (hits > 0) ? static_cast<float>(evaluations / hits) : 0.0f;
      cost.parts.at(index) = (hits > 0) ? static_cast<float>(parts / hits) : 0.0f;
   }
}

// counts each part's computations over every cost_sample_spacing-th pixel of one frame
std::vector<PartCost> measurePartCosts(const Scene& scene, ViewportRenderer& renderer, const FramedView& framed, ViewportSettings settings)
{
   renderer.resetCostPerPart(scene.nextId());
   settings.cost_sample_spacing = cost_sample_spacing;
   renderer.render(framed.width, framed.height, framed.camera, settings);
   return rendercost::partCosts(scene, renderer.readCostPerPart());
}

// writes rows of 8-bit RGBA pixels that start at the bottom, as GL returns them
bool writeRows(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& pixels)
{
   stbi_flip_vertically_on_write(1);
   return stbi_write_png(path.string().c_str(), width, height, rgba_channels, pixels.data(), width * rgba_channels) != 0;
}

std::filesystem::path guidesPath(const std::filesystem::path& picture)
{
   auto path = picture;
   return path.replace_filename(picture.stem().string() + "_guides.png");
}

// writes a picture to `path`, and next to it a copy with the framed view's guides when it has any
bool writePicture(const std::filesystem::path& path, const FramedView& framed, std::vector<unsigned char> pixels)
{
   if (!writeRows(path, framed.width, framed.height, pixels))
   {
      return false;
   }
   if (framed.guides.empty())
   {
      return true;
   }
   auto lines = framed.guides;
   for (auto& line : lines)
   {
      for (auto& point : line)
      {
         point.y = 1.0f - point.y;  // the rows start at the bottom
      }
   }
   cameraguides::drawInto(pixels, {framed.width, framed.height}, lines);
   return writeRows(guidesPath(path), framed.width, framed.height, pixels);
}

std::vector<unsigned char> opaquePixels(const ViewportRenderer& renderer, int width, int height)
{
   auto pixels = readTextureRgba(renderer.colorTexture(), width, height);
   for (auto i = 3u; i < pixels.size(); i += rgba_channels)
   {
      pixels[i] = 255;  // the viewport image is opaque; its alpha channel carries nothing
   }
   return pixels;
}

// draws the framed picture until it is smooth, writes it to `rendered.path` and checks it; `label` names it in errors
bool finishPicture(
   ViewportRenderer& renderer,
   const FramedView& framed,
   const ViewportSettings& settings,
   bool has_bounds,
   const std::string& label,
   RenderedView& rendered,
   std::string& error
)
{
   const auto drawing_start = std::chrono::steady_clock::now();
   renderer.render(framed.width, framed.height, framed.camera, settings);
   while (renderer.isRefining())
   {
      renderer.render(framed.width, framed.height, framed.camera, settings);
   }
   glFinish();
   rendered.seconds += std::chrono::duration<float>(std::chrono::steady_clock::now() - drawing_start).count();
   if (glGetGraphicsResetStatus() != GL_NO_ERROR)
   {
      error =
         "the graphics driver was reset while drawing the " + label + ", which happens when the GPU is busy with one frame for too long";
      return false;
   }
   rendered.coverage = measureCoverage(renderer, framed.width, framed.height);
   if (!writePicture(rendered.path, framed, opaquePixels(renderer, framed.width, framed.height)))
   {
      error = "cannot write " + rendered.path.string();
      return false;
   }
   // The image is written first, so the broken picture can be looked at.
   if (const auto share = renderer.pollShadingFailures(true).value_or(0.0f); share > broken_shading_share)
   {
      error = "the " + label + " is wrong: the shading of " + std::to_string(std::lround(share * 100.0f)) +
              "% of its pixels came out as invalid numbers (magenta in " + rendered.path.generic_string() +
              "). The graphics driver compiled the scene's shader incorrectly, which happens with very large scenes.";
      return false;
   }
   if (has_bounds && (rendered.coverage <= 0.0f))
   {
      error = "the " + label + " is wrong: it frames the model's measured box but hits no surface in it (see " +
              rendered.path.generic_string() + "). The graphics driver compiled the scene's shader incorrectly.";
      return false;
   }
   return true;
}

// One camera for every turn: as far out as the widest turn needs, then cropped to where the model shows in any turn,
// so the model keeps its size and place while it turns. A given frame box is used as it is, without the crop.
std::vector<FramedView> frameTurntable(
   ViewportRenderer& renderer,
   const ViewportSettings& settings,
   const SceneRenderOptions& options,
   const Bounds& bounds,
   const Bounds& model
)
{
   const auto frames = options.turntable_frames;
   const auto size = options.size;
   const auto start = threeQuarterDirection(options);
   std::vector<ViewDirection> directions;
   auto aspect = 1.0f / max_aspect;
   for (auto frame = 0; frame < frames; ++frame)
   {
      directions.push_back(orbitDirection(start, full_turn_degrees * static_cast<float>(frame) / static_cast<float>(frames)));
      aspect = std::max(aspect, aspectOf(boxHalfExtent(directions.back(), bounds)));
   }
   auto distance = 0.0f;
   for (const auto& direction : directions)
   {
      distance = std::max(distance, perspectiveDistance(direction, bounds, aspect));
   }
   std::vector<FramedView> views;
   std::optional<ImageRect> covered;
   for (const auto& direction : directions)
   {
      views.push_back(perspectiveView(direction, bounds, model, aspect, distance, size));
      if (options.frame)
      {
         continue;
      }
      renderer.render(views.back().width, views.back().height, views.back().camera, settings);
      if (const auto rect = coveredRect(renderer, views.back().width, views.back().height))
      {
         covered = covered ? ImageRect{glm::min(covered->min, rect->min), glm::max(covered->max, rect->max)} : *rect;
      }
   }
   if (covered)
   {
      for (auto& view : views)
      {
         view = refit(view, *covered, size);
      }
   }
   return views;
}
bool tracePicture(
   ViewportRenderer& renderer,
   const GeneratedScene& generated,
   const FramedView& framed,
   const std::optional<ShotCamera>& camera,
   PathTraceSettings settings,
   const std::filesystem::path& path,
   std::string& error
)
{
   if (camera)
   {
      settings.lens_radius_mm = camera->lens_radius_mm;
      settings.focus_mm = (camera->focus_mm > 0.0f) ? camera->focus_mm : glm::distance(camera->eye, camera->target);
   }
   std::vector<unsigned char> pixels;
   if (!renderer.tracePaths(generated, {framed.width, framed.height}, framed.camera, settings, pixels, error))
   {
      return false;
   }
   if (!writePicture(path, framed, std::move(pixels)))
   {
      error = "cannot write " + path.string();
      return false;
   }
   return true;
}

// the lines asked for, placed for a framed view
std::vector<cameraguides::Stroke> guidesFor(const SceneRenderOptions& options, const FramedView& framed, const SceneBounds& bounds)
{
   auto strokes = cameraguides::compositionLines(options.guides);
   const auto object = (options.size_reference_object > 0) ? bounds.boundsOf(options.size_reference_object) : std::nullopt;
   Bounds subject = object.value_or(bounds.sceneBounds().value_or(Bounds{glm::vec3(0.0f), glm::vec3(0.0f)}));
   if (!object && options.camera)
   {
      subject = {options.camera->target, options.camera->target};
   }
   const cameraguides::PictureView view{
      framed.camera.view, framed.camera.projection, static_cast<float>(framed.width) / static_cast<float>(framed.height)
   };
   const auto reference = cameraguides::sizeReferenceLines(options.guides.size_reference, view, subject);
   strokes.insert(strokes.end(), reference.begin(), reference.end());
   return strokes;
}

// true when a visible shape has no box around it, so the scene goes on outside the measured one
bool goesOnForever(const SceneObject& object, const SceneBounds& bounds)
{
   if (!object.visible || (object.kind == SceneObject::Kind::Light))
   {
      return false;
   }
   if (object.kind == SceneObject::Kind::Shape)
   {
      return !bounds.boundsOf(object.id);
   }
   return std::ranges::any_of(object.children, [&](const SceneObject& child) { return goesOnForever(child, bounds); });
}

// the scene's parameters at evenly spread moments while the shutter is open; nothing when the scene stands still or its
// code changes on the way
std::vector<std::vector<float>> shutterParameters(
   const Scene& scene,
   const NodeLibrary& library,
   const SceneRenderOptions& options,
   const ObjectBoundsMap& bounds,
   const std::string& code,
   float start
)
{
   constexpr int moments = 64;
   std::vector<std::vector<float>> parameters;
   if (!animation::moves(scene))
   {
      return parameters;
   }
   auto moving = scene;
   const auto shutter = options.path_trace.look.shutter;
   const auto count = (shutter > 0.0f) ? std::min(moments, options.path_trace.passes) : 1;
   for (auto i = 0; i < count; ++i)
   {
      const auto time = start + shutter * (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
      animation::apply(moving, library, animation::sceneTime(scene.animation, time));
      auto generated = generateSceneCode(moving, library, ParameterBinding::Live, &bounds, oneOffLayout(moving));
      if (generated.code != code)
      {
         return {};
      }
      parameters.push_back(std::move(generated.parameters));
   }
   return parameters;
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
   const auto framed =
      options.frame.value_or(result.bounds.value_or(Bounds{glm::vec3(-fallback_half_size_mm), glm::vec3(fallback_half_size_mm)}));
   const auto model = result.bounds.value_or(framed);

   ViewportRenderer renderer;
   if (!renderer.initialize(error))
   {
      return false;
   }
   auto generated = options.surface_check
                       ? generateSurfaceCheckCode(scene, library, &bounds.objectBounds(), oneOffLayout(scene))
                       : generateSceneCode(scene, library, ParameterBinding::Live, &bounds.objectBounds(), oneOffLayout(scene));
   const auto plain_code = generated.code;
   if (options.cost)
   {
      generated.code = rendercost::costViewCode(generated.code);
   }
   result.generator_messages = generated.errors;
   result.generator_messages.insert(result.generator_messages.end(), generated.warnings.begin(), generated.warnings.end());
   if (!renderer.setScene(generated))
   {
      error = "the scene shader does not compile:\n" + renderer.compileError();
      return false;
   }
   auto path_trace = options.path_trace;
   if (path_trace.passes > 0)
   {
      path_trace.shutter_parameters = shutterParameters(scene, library, options, bounds.objectBounds(), generated.code, options.time);
      if (path_trace.look.shutter <= 0.0f)
      {
         path_trace.shutter_parameters.clear();  // the scene already shows this moment
      }
   }
   // the stored distances hold for one moment only
   if (!options.exact && path_trace.shutter_parameters.empty() && result.bounds)
   {
      auto baked = generated;
      baked.code = plain_code;
      if (!renderer.bakeDistances(baked, *result.bounds, error, true, goesOnForever(scene.root(), bounds)))
      {
         error = "cannot store the scene's distance field:\n" + error;
         return false;
      }
      result.bake = renderer.bakeStatistics();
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
   settings.matcap = options.matcap;
   settings.matcap_tint = options.matcap_tint;
   settings.print_check = options.print_check;
   settings.print_min_wall_mm = options.print_limits.min_wall_mm;
   settings.print_overhang_degrees = options.print_limits.overhang_degrees;
   settings.print_plate_z = result.bounds ? result.bounds->min.z : 0.0f;
   settings.surface_check_mm = options.surface_check_mm.value_or(surfacecheck::squareSizeFor(framed));
   if (options.film_frames > 0)
   {
      if (!options.camera || (path_trace.passes <= 0))
      {
         error = "a film needs --path-trace and a camera, from the scene's timeline or --camera";
         return false;
      }
      const auto has_track = !scene.animation.camera.empty();
      for (auto frame = 0; frame < options.film_frames; ++frame)
      {
         const auto start = std::chrono::steady_clock::now();
         const auto time = options.time + static_cast<float>(frame) / options.film_fps;
         path_trace.shutter_parameters = shutterParameters(scene, library, options, bounds.objectBounds(), generated.code, time);
         const auto camera = has_track ? cameraAt(scene.animation.camera, animation::sceneTime(scene.animation, time)) : options.camera;
         char number[16];
         std::snprintf(number, sizeof(number), "%04d", frame);
         RenderedView rendered;
         rendered.name = std::string("film_") + number;
         rendered.path = options.folder / (options.file_prefix + "_" + rendered.name + ".png");
         if (!tracePicture(renderer, generated, placeCamera(*camera, options.size), camera, path_trace, rendered.path, error))
         {
            return false;
         }
         rendered.coverage = 1.0f;
         rendered.seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
         result.views.push_back(rendered);
      }
      return true;
   }
   if (options.turntable_frames > 0)
   {
      const auto views = frameTurntable(renderer, settings, options, framed, model);
      for (auto frame = 0; frame < options.turntable_frames; ++frame)
      {
         char number[16];
         std::snprintf(number, sizeof(number), "%03d", frame);
         RenderedView rendered;
         rendered.name = std::string("turntable_") + number;
         rendered.path = options.folder / (options.file_prefix + "_" + rendered.name + ".png");
         if (!finishPicture(
                renderer,
                views.at(static_cast<std::size_t>(frame)),
                settings,
                result.bounds.has_value(),
                "turntable frame " + std::string(number),
                rendered,
                error
             ))
         {
            return false;
         }
         result.views.push_back(rendered);
      }
      return true;
   }
   for (const auto view : options.views)
   {
      const auto framing_start = std::chrono::steady_clock::now();
      auto framed_view = options.camera ? placeCamera(*options.camera, options.size) : frameView(view, options, framed, model);
      renderer.render(framed_view.width, framed_view.height, framed_view.camera, settings);
      // a given frame box keeps the camera as it is, so pictures of an animation share one camera
      for (auto pass = 0; (pass < fit_passes) && !options.frame && !options.camera; ++pass)
      {
         const auto rect = coveredRect(renderer, framed_view.width, framed_view.height);
         if (!rect)
         {
            break;
         }
         framed_view = refit(framed_view, *rect, options.size);
         renderer.render(framed_view.width, framed_view.height, framed_view.camera, settings);
      }
      RenderedView rendered;
      rendered.view = view;
      rendered.name = sceneViewName(view);
      const auto picture_path = options.folder / (options.file_prefix + "_" + rendered.name + ".png");
      // the live picture is there long before the traced one, so its name must not promise the finished picture
      const auto live_picture_path = options.folder / (options.file_prefix + "_" + rendered.name + "_live_preview.png");
      rendered.path = (options.path_trace.passes > 0) ? live_picture_path : picture_path;
      rendered.seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - framing_start).count();
      framed_view.guides = guidesFor(options, framed_view, bounds);
      if (!framed_view.guides.empty())
      {
         rendered.guides_path = guidesPath(rendered.path);
      }
      if (!finishPicture(renderer, framed_view, settings, result.bounds.has_value(), rendered.name + " view", rendered, error))
      {
         return false;
      }
      if (options.path_trace.passes > 0)
      {
         const auto tracing_start = std::chrono::steady_clock::now();
         if (!tracePicture(renderer, generated, framed_view, options.camera, path_trace, picture_path, error))
         {
            return false;
         }
         rendered.path = picture_path;
         std::error_code leftover;  // a preview that cannot be deleted does no harm
         std::filesystem::remove(live_picture_path, leftover);
         rendered.seconds += std::chrono::duration<float>(std::chrono::steady_clock::now() - tracing_start).count();
      }
      const auto width = framed_view.width;
      const auto height = framed_view.height;
      if (options.cost)
      {
         ViewCost cost;
         auto parts_settings = settings;
         parts_settings.cost_parts = true;
         renderer.render(width, height, framed_view.camera, parts_settings);
         cost.parts_path = options.folder / (options.file_prefix + "_" + sceneViewName(view) + "_parts.png");
         if (!writeRows(cost.parts_path, width, height, opaquePixels(renderer, width, height)))
         {
            error = "cannot write " + cost.parts_path.string();
            return false;
         }
         measureStageCosts(renderer, framed_view, settings, cost);
         cost.per_part = measurePartCosts(scene, renderer, framed_view, settings);
         cost.per_top_part = rendercost::sumByTopPart(scene, cost.per_part);
         rendered.cost = std::move(cost);
      }
      result.views.push_back(rendered);
   }
   return true;
}
