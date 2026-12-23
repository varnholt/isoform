#include "core/skeleton.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

namespace
{
// balls this close to each other's mirror image count as a mirrored pair, millimetres
constexpr float mirror_tolerance_mm = 0.01f;
// shorter links than this are a single ball
constexpr float min_link_length_mm = 1e-4f;

float dot2(const glm::vec3& v)
{
   return glm::dot(v, v);
}

glm::vec4 boundingSphere(const skeleton::Link& link)
{
   const glm::vec3 centre = 0.5f * (link.a + link.b);
   return {centre, 0.5f * glm::length(link.b - link.a) + std::max(link.ra, link.rb)};
}

skeleton::Link ball(const glm::vec3& at, float radius)
{
   skeleton::Link link{at, radius, at, radius, {}};
   link.bound = boundingSphere(link);
   return link;
}
}  // namespace

namespace skeleton
{
std::vector<Link> links(const std::vector<SkeletonBall>& balls)
{
   std::vector<Link> result;
   std::vector<bool> has_children(balls.size(), false);
   for (const auto& entry : balls)
   {
      if ((entry.parent >= 0) && (entry.parent < static_cast<int>(balls.size())))
      {
         has_children[static_cast<std::size_t>(entry.parent)] = true;
      }
   }
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      const SkeletonBall& child = balls[i];
      if ((child.parent < 0) || (child.parent >= static_cast<int>(balls.size())))
      {
         if (!has_children[i])
         {
            result.push_back(ball(child.position, child.radius));
         }
         continue;
      }
      const SkeletonBall& parent = balls[static_cast<std::size_t>(child.parent)];
      const float length = glm::length(child.position - parent.position);
      // a round cone needs each end ball to stick out of the other; otherwise the larger ball is all there is
      if ((length < min_link_length_mm) || (std::abs(parent.radius - child.radius) >= length))
      {
         const SkeletonBall& larger = (parent.radius >= child.radius) ? parent : child;
         result.push_back(ball(larger.position, larger.radius));
         continue;
      }
      Link link{parent.position, parent.radius, child.position, child.radius, {}};
      link.bound = boundingSphere(link);
      result.push_back(link);
   }
   return result;
}

float roundCone(const glm::vec3& p, const Link& link)
{
   // iq's round cone between two points: https://iquilezles.org/articles/distfunctions/
   const glm::vec3 ba = link.b - link.a;
   const float l2 = glm::dot(ba, ba);
   if (l2 < min_link_length_mm * min_link_length_mm)
   {
      return glm::length(p - link.a) - link.ra;
   }
   const float rr = link.ra - link.rb;
   const float a2 = l2 - rr * rr;
   const float il2 = 1.0f / l2;
   const glm::vec3 pa = p - link.a;
   const float y = glm::dot(pa, ba);
   const float z = y - l2;
   const float x2 = dot2(pa * l2 - ba * y);
   const float y2 = y * y * l2;
   const float z2 = z * z * l2;
   const float k = ((rr > 0.0f) ? 1.0f : ((rr < 0.0f) ? -1.0f : 0.0f)) * rr * rr * x2;
   const float sign_z = (z > 0.0f) ? 1.0f : ((z < 0.0f) ? -1.0f : 0.0f);
   const float sign_y = (y > 0.0f) ? 1.0f : ((y < 0.0f) ? -1.0f : 0.0f);
   if (sign_z * a2 * z2 > k)
   {
      return std::sqrt(x2 + z2) * il2 - link.rb;
   }
   if (sign_y * a2 * y2 < k)
   {
      return std::sqrt(x2 + y2) * il2 - link.ra;
   }
   return (std::sqrt(x2 * a2 * il2) + y * rr) * il2 - link.ra;
}

float distance(const std::vector<SkeletonBall>& balls, float blend, const glm::vec3& p)
{
   std::vector<float> values;
   float nearest = 1e9f;
   for (const Link& link : links(balls))
   {
      values.push_back(roundCone(p, link));
      nearest = std::min(nearest, values.back());
   }
   if (blend <= 0.0f)
   {
      return nearest;
   }
   // the smooth minimum of every link, starting from the nearest one, as the shader does; links farther than blend
   // from the nearest change nothing, which lets the shader skip them
   float d = nearest;
   for (const float value : values)
   {
      const float h = std::max(blend - std::abs(d - value), 0.0f) / blend;
      d = std::min(d, value) - h * h * blend * 0.25f;
   }
   return d + 0.25f * blend;
}

std::vector<SkeletonBall> clampBalls(std::vector<SkeletonBall> balls, const std::vector<SkeletonBall>& defaults)
{
   if (static_cast<int>(balls.size()) < min_skeleton_balls)
   {
      return defaults;
   }
   if (static_cast<int>(balls.size()) > max_skeleton_balls)
   {
      balls.resize(max_skeleton_balls);
   }
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      SkeletonBall& entry = balls[i];
      entry.radius = std::max(entry.radius, min_radius);
      if ((entry.parent >= static_cast<int>(i)) || (entry.parent < -1) || ((entry.parent == -1) && (i > 0)))
      {
         entry.parent = (i == 0) ? -1 : 0;
      }
   }
   return balls;
}

int addChild(std::vector<SkeletonBall>& balls, int parent, const glm::vec3& position, float radius)
{
   if ((static_cast<int>(balls.size()) >= max_skeleton_balls) || (parent < 0) || (parent >= static_cast<int>(balls.size())))
   {
      return -1;
   }
   balls.push_back({position, std::max(radius, min_radius), parent});
   return static_cast<int>(balls.size()) - 1;
}

bool removeBall(std::vector<SkeletonBall>& balls, int index)
{
   if ((index < 0) || (index >= static_cast<int>(balls.size())) || (static_cast<int>(balls.size()) <= min_skeleton_balls))
   {
      return false;
   }
   int new_parent = balls[static_cast<std::size_t>(index)].parent;
   int first_child = -1;
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      if (balls[i].parent != index)
      {
         continue;
      }
      if ((new_parent < 0) && (first_child < 0))
      {
         // the root goes: its first child takes over
         first_child = static_cast<int>(i);
         balls[i].parent = -1;
         continue;
      }
      balls[i].parent = (new_parent >= 0) ? new_parent : first_child;
   }
   balls.erase(balls.begin() + index);
   for (SkeletonBall& entry : balls)
   {
      if (entry.parent > index)
      {
         --entry.parent;
      }
   }
   return true;
}

int mirrorOf(const std::vector<SkeletonBall>& balls, int index)
{
   if ((index < 0) || (index >= static_cast<int>(balls.size())))
   {
      return -1;
   }
   const glm::vec3 at = balls[static_cast<std::size_t>(index)].position;
   if (std::abs(at.x) <= mirror_tolerance_mm)
   {
      return index;
   }
   const glm::vec3 mirrored(-at.x, at.y, at.z);
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      if ((static_cast<int>(i) != index) && (glm::length(balls[i].position - mirrored) <= mirror_tolerance_mm))
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}
}  // namespace skeleton
