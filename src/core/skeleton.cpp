#include "core/skeleton.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>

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
namespace
{
struct Piece
{
   int parent = -1;  //!< the ball the piece hangs from, -1 for the root
   int a = -1;       //!< the balls the piece joins; the same ball twice for a piece that is a single ball
   int b = -1;
};

// the root ball, then every other ball with the link that leads to it; the pieces that hang from one ball follow each
// other
std::vector<Piece> pieces(const std::vector<SkeletonBall>& balls)
{
   std::vector<Piece> result;
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      const SkeletonBall& child = balls[i];
      const int index = static_cast<int>(i);
      if ((child.parent < 0) || (child.parent >= static_cast<int>(balls.size())))
      {
         result.push_back({-1, index, index});
         continue;
      }
      const SkeletonBall& parent = balls[static_cast<std::size_t>(child.parent)];
      const float length = glm::length(child.position - parent.position);
      // a round cone needs each end ball to stick out of the other; otherwise the larger ball is all there is. A parent
      // that holds its child is there already.
      if ((length < min_link_length_mm) || (std::abs(parent.radius - child.radius) >= length))
      {
         if (child.radius > parent.radius)
         {
            result.push_back({child.parent, index, index});
         }
         continue;
      }
      result.push_back({child.parent, child.parent, index});
   }
   std::stable_sort(result.begin(), result.end(), [](const Piece& a, const Piece& b) { return a.parent < b.parent; });
   return result;
}
}  // namespace

std::vector<std::pair<int, int>> linkBalls(const std::vector<SkeletonBall>& balls)
{
   std::vector<std::pair<int, int>> result;
   for (const Piece& piece : pieces(balls))
   {
      result.emplace_back(piece.a, piece.b);
   }
   return result;
}

std::vector<Link> links(const std::vector<SkeletonBall>& balls)
{
   const std::vector<Piece> all = pieces(balls);
   std::vector<Link> result;
   for (const Piece& piece : all)
   {
      const SkeletonBall& first = balls[static_cast<std::size_t>(piece.a)];
      const SkeletonBall& second = balls[static_cast<std::size_t>(piece.b)];
      Link link = ball(first.position, first.radius);
      if (piece.a != piece.b)
      {
         link = {first.position, first.radius, second.position, second.radius, {}};
         link.bound = boundingSphere(link);
      }
      // each piece names the pieces that start at its second ball
      for (std::size_t j = 0; j < all.size(); ++j)
      {
         if (all[j].parent != piece.b)
         {
            continue;
         }
         if (link.child_count == 0)
         {
            link.first_child = static_cast<int>(j);
         }
         ++link.child_count;
      }
      result.push_back(link);
   }
   return result;
}

std::vector<ShortLink> shortLinks(const std::vector<SkeletonBall>& balls)
{
   const auto pairs = linkBalls(balls);
   const auto all = links(balls);
   constexpr auto no_row = -1;
   std::vector<int> row_of_ball(balls.size(), no_row);
   std::vector<ShortLink> rows;
   for (std::size_t i = 0; i < all.size(); ++i)
   {
      row_of_ball[static_cast<std::size_t>(pairs[i].second)] = static_cast<int>(i);
      rows.push_back({all[i].b, all[i].rb, 0, all[i].first_child, all[i].child_count});
   }
   for (std::size_t i = 0; i < all.size(); ++i)
   {
      auto& row = row_of_ball[static_cast<std::size_t>(pairs[i].first)];
      if (row == no_row)
      {
         row = static_cast<int>(rows.size());
         rows.push_back({all[i].a, all[i].ra, row, 0, 0});
      }
      rows[i].from = row;
   }
   return rows;
}

glm::mat3 rotationMatrix(const glm::vec3& degrees)
{
   const glm::vec3 r = glm::radians(degrees);
   const glm::mat3 x(1.0f, 0.0f, 0.0f, 0.0f, std::cos(r.x), std::sin(r.x), 0.0f, -std::sin(r.x), std::cos(r.x));
   const glm::mat3 y(std::cos(r.y), 0.0f, -std::sin(r.y), 0.0f, 1.0f, 0.0f, std::sin(r.y), 0.0f, std::cos(r.y));
   const glm::mat3 z(std::cos(r.z), std::sin(r.z), 0.0f, -std::sin(r.z), std::cos(r.z), 0.0f, 0.0f, 0.0f, 1.0f);
   return z * y * x;
}

glm::vec3 eulerDegrees(const glm::mat3& rotation, const glm::vec3& near)
{
   constexpr float lock = 1e-5f;
   const auto unwrap = [](float degrees, float target) { return degrees + 360.0f * std::round((target - degrees) / 360.0f); };
   const float sin_y = std::clamp(-rotation[0][2], -1.0f, 1.0f);
   const float first = std::asin(sin_y);
   glm::vec3 best(0.0f);
   float best_distance = -1.0f;
   for (const float y : {first, glm::pi<float>() - first})
   {
      // Z from the first column; straight up or down (gimbal lock) Z stays where it was and X takes the whole turn
      const float cos_y = std::cos(y);
      const float z = (std::abs(cos_y) > lock) ? std::atan2(rotation[0][1] / cos_y, rotation[0][0] / cos_y) : glm::radians(near.z);
      const glm::mat3 rest = glm::transpose(rotationMatrix({0.0f, glm::degrees(y), glm::degrees(z)})) * rotation;
      const float x = std::atan2(rest[1][2], rest[1][1]);
      const glm::vec3 candidate(unwrap(glm::degrees(x), near.x), unwrap(glm::degrees(y), near.y), unwrap(glm::degrees(z), near.z));
      const glm::vec3 offset = glm::abs(candidate - near);
      const float distance = offset.x + offset.y + offset.z;
      if ((best_distance < 0.0f) || (distance < best_distance))
      {
         best = candidate;
         best_distance = distance;
      }
   }
   return best;
}

bool isPosed(const std::vector<SkeletonBall>& balls)
{
   return std::any_of(balls.begin(), balls.end(), [](const SkeletonBall& entry) { return entry.rotation_degrees != glm::vec3(0.0f); });
}

namespace
{
/// \brief the joint frames of all balls; parents come before their children, so one pass is enough.
std::vector<glm::mat3> jointFrames(const std::vector<SkeletonBall>& balls)
{
   std::vector<glm::mat3> frames(balls.size(), glm::mat3(1.0f));
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      const int parent = balls[i].parent;
      const glm::mat3 above =
         ((parent >= 0) && (parent < static_cast<int>(i))) ? frames[static_cast<std::size_t>(parent)] : glm::mat3(1.0f);
      frames[i] = above * rotationMatrix(balls[i].rotation_degrees);
   }
   return frames;
}
}  // namespace

std::vector<SkeletonBall> posed(const std::vector<SkeletonBall>& balls)
{
   if (!isPosed(balls))
   {
      return balls;
   }
   const auto frames = jointFrames(balls);
   std::vector<SkeletonBall> result = balls;
   for (std::size_t i = 0; i < balls.size(); ++i)
   {
      const int parent = balls[i].parent;
      if ((parent < 0) || (parent >= static_cast<int>(i)))
      {
         continue;
      }
      const auto p = static_cast<std::size_t>(parent);
      result[i].position = result[p].position + frames[p] * (balls[i].position - balls[p].position);
   }
   return result;
}

glm::mat3 jointFrame(const std::vector<SkeletonBall>& balls, int index)
{
   if ((index < 0) || (index >= static_cast<int>(balls.size())))
   {
      return glm::mat3(1.0f);
   }
   return jointFrames(balls)[static_cast<std::size_t>(index)];
}

glm::vec3 restPosition(const std::vector<SkeletonBall>& balls, int index, const glm::vec3& posed_position)
{
   if ((index < 0) || (index >= static_cast<int>(balls.size())))
   {
      return posed_position;
   }
   const int parent = balls[static_cast<std::size_t>(index)].parent;
   if ((parent < 0) || (parent >= index) || !isPosed(balls))
   {
      return posed_position;
   }
   const auto shown = posed(balls);
   const auto p = static_cast<std::size_t>(parent);
   return balls[p].position + glm::transpose(jointFrame(balls, parent)) * (posed_position - shown[p].position);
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

float smoothMin(float a, float b, float k)
{
   const float h = std::max(k - std::abs(a - b), 0.0f) / k;
   return std::min(a, b) - h * h * k * 0.25f;
}

float smoothMax(float a, float b, float k)
{
   return -smoothMin(-a, -b, k);
}

glm::vec2 pastEnds(const Link& link, const glm::vec3& p)
{
   // the round cone touches each end ball on a circle; returns how far p lies past the plane of each circle, out
   // towards the ball (first end, second end)
   const glm::vec3 ba = link.b - link.a;
   const float length = glm::length(ba);
   const float along = glm::dot(p - link.a, ba / length);
   const float sine = (link.ra - link.rb) / length;
   return {link.ra * sine - along, along - (length + link.rb * sine)};
}

BlendPieces blendPieces(const std::vector<Link>& pieces, std::size_t index, const glm::vec3& p, float value, float blend)
{
   const float softness = blend * end_cut_softness;
   const Link& link = pieces[index];
   const bool lone = (link.a == link.b);
   BlendPieces result;
   result.ball = glm::length(p - link.b) - link.rb;
   if (!lone)
   {
      const glm::vec2 past = pastEnds(link, p);
      result.body = smoothMax(smoothMax(value, past.x, softness), past.y, softness);
      result.ball = smoothMax(result.ball, -past.y, softness);
   }
   // the ball stops where the links that hang from it start
   for (int j = link.first_child; j < link.first_child + link.child_count; ++j)
   {
      const Link& other = pieces[static_cast<std::size_t>(j)];
      if (other.a != other.b)
      {
         result.ball = smoothMax(result.ball, -pastEnds(other, p).x, softness);
      }
   }
   return result;
}

float distance(const std::vector<SkeletonBall>& balls, float blend, const glm::vec3& p)
{
   const std::vector<Link> pieces = links(balls);
   std::vector<float> values;
   float nearest = 1e9f;
   for (const Link& link : pieces)
   {
      values.push_back(roundCone(p, link));
      nearest = std::min(nearest, values.back());
   }
   if (blend <= 0.0f)
   {
      return nearest;
   }
   // iq's polynomial smooth minimum, as the shader does, over every ball and every link's body (blendPieces), starting
   // from the nearest distance; pieces farther than blend from the nearest change nothing. Each ball counts once, and
   // a link's body ends where it touches its balls, so a ball where several links meet keeps its radius and a straight
   // chain stays straight. The piece the surface belongs to, blended with itself, lowers the distance by a quarter
   // blend, which the end gives back.
   float d = nearest;
   for (std::size_t i = 0; i < pieces.size(); ++i)
   {
      const BlendPieces piece = blendPieces(pieces, i, p, values[i], blend);
      d = smoothMin(d, piece.body, blend);
      d = smoothMin(d, piece.ball, blend);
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
   balls.push_back({position, std::max(radius, min_radius), parent, glm::vec3(0.0f)});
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

float draggedRadius(float start_radius, float start_pixels, float press_pixels, float mouse_pixels)
{
   if (start_pixels <= 0.0f)
   {
      return start_radius;
   }
   const float pixels = start_pixels + (mouse_pixels - press_pixels);
   return std::max(start_radius * pixels / start_pixels, min_radius);
}
}  // namespace skeleton
