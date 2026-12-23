#include "core/curvetube.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

namespace
{
constexpr float min_spacing = 0.05f;
constexpr float smoothing_weight = 0.5f;
constexpr float fine_share = 0.25f;  // the fine resampling for smoothing, as a share of the ball spacing
constexpr int fine_passes = 4;       // smoothing passes on the fine resampling per smoothing step
constexpr int max_fine_points = 20000;

// points along the polyline at the given arc lengths, in increasing order
std::vector<glm::vec3> pointsAt(const std::vector<glm::vec3>& stroke, const std::vector<float>& positions)
{
   std::vector<glm::vec3> result;
   float walked = 0.0f;  // arc length at the start of the current segment
   std::size_t segment = 0;
   for (const float target : positions)
   {
      while ((segment + 2 < stroke.size()) && (walked + glm::distance(stroke[segment], stroke[segment + 1]) < target))
      {
         walked += glm::distance(stroke[segment], stroke[segment + 1]);
         ++segment;
      }
      const float piece = glm::distance(stroke[segment], stroke[segment + 1]);
      const float t = (piece > 0.0f) ? std::clamp((target - walked) / piece, 0.0f, 1.0f) : 0.0f;
      result.push_back(glm::mix(stroke[segment], stroke[segment + 1], t));
   }
   return result;
}

// count arc lengths from 0 to length, evenly spaced
std::vector<float> evenPositions(float length, int count)
{
   std::vector<float> positions;
   for (int i = 0; i < count; ++i)
   {
      positions.push_back(length * static_cast<float>(i) / static_cast<float>(count - 1));
   }
   return positions;
}

float length(const std::vector<glm::vec3>& points)
{
   float total = 0.0f;
   for (std::size_t i = 1; i < points.size(); ++i)
   {
      total += glm::distance(points[i - 1], points[i]);
   }
   return total;
}

// one pass of Laplacian smoothing that keeps both ends where the stroke started and stopped
void smooth(std::vector<glm::vec3>& points)
{
   std::vector<glm::vec3> smoothed = points;
   for (std::size_t i = 1; i + 1 < points.size(); ++i)
   {
      smoothed[i] = glm::mix(points[i], 0.5f * (points[i - 1] + points[i + 1]), smoothing_weight);
   }
   points = std::move(smoothed);
}
}  // namespace

namespace curvetube
{
std::vector<SkeletonBall> balls(const std::vector<glm::vec3>& stroke, const Settings& settings)
{
   const float radius = std::max(settings.radius, skeleton::min_radius);
   const float end_radius = std::max(radius * std::max(settings.end_scale, 0.0f), skeleton::min_radius);
   const float raw_length = length(stroke);
   if ((stroke.size() < 2) || (raw_length <= 0.0f))
   {
      return {};
   }
   const float spacing = std::max(settings.spacing, min_spacing);

   // the jitter of a hand-drawn stroke is evened out on a fine resampling first, so it does not add length
   const float fine_step = fine_share * spacing * std::max(radius, end_radius);
   const int fine_count = std::clamp(static_cast<int>(raw_length / fine_step) + 2, 2, max_fine_points);
   std::vector<glm::vec3> fine = pointsAt(stroke, evenPositions(raw_length, fine_count));
   for (int pass = 0; pass < settings.smoothing * fine_passes; ++pass)
   {
      smooth(fine);
   }
   const float total = length(fine);
   if (total <= 0.0f)
   {
      return {};
   }

   // balls a share of their own radius apart, so a tapering tube stays round down to its tip
   const auto radiusAt = [&](float position) { return glm::mix(radius, end_radius, position / total); };
   std::vector<float> positions{0.0f};
   while (positions.back() < total)
   {
      positions.push_back(positions.back() + spacing * radiusAt(positions.back()));
   }
   // the last step overshoots the end: all steps shrink a little so the last ball lands on it
   const float fit = total / positions.back();
   for (float& position : positions)
   {
      position *= fit;
   }
   if (static_cast<int>(positions.size()) > max_skeleton_balls)
   {
      // too many for one skeleton: the same spacing pattern, stretched
      const float stretch = static_cast<float>(positions.size() - 1) / static_cast<float>(max_skeleton_balls - 1);
      std::vector<float> fewer;
      for (int i = 0; i < max_skeleton_balls; ++i)
      {
         fewer.push_back(positions[std::min(positions.size() - 1, static_cast<std::size_t>(std::lround(i * stretch)))]);
      }
      positions = std::move(fewer);
   }
   const std::vector<glm::vec3> points = pointsAt(fine, positions);

   std::vector<SkeletonBall> result;
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      result.push_back({points[i], std::max(radiusAt(positions[i]), skeleton::min_radius), static_cast<int>(i) - 1});
   }
   return result;
}
}  // namespace curvetube
