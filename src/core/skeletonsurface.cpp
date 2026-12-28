#include "core/skeletonsurface.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <optional>
#include <utility>

namespace skeleton
{
namespace
{
// a branch's child carries its parent's part on when it turns away by less than this (cosine of 60 degrees)
constexpr float carry_on_cosine = 0.5f;
// two children whose turns differ by less than this (in cosine) are a mirrored pair, like a pair of ears
constexpr float twin_cosine_difference = 0.05f;
// how much farther a ball that ends a part counts, so the part it belongs to wins where both measure the ball, mm
constexpr float foreign_ball_margin_mm = 0.05f;
// shorter links than this are measured as a single ball, mm
constexpr float min_axis_length_mm = 1e-4f;
// a round cone whose end balls differ by nearly their distance is measured as if it tapered a little less
constexpr float max_taper_sine = 0.999f;

constexpr float half_pi = glm::half_pi<float>();
constexpr float tau = glm::two_pi<float>();
/// how many points round a row measure the blend's fillet (the shader's skeleton_row_samples)
constexpr int row_samples = 16;
/// the deepest fillet a row counts, as a share of the blend radius: the smooth minimum's fillet is at most this deep
constexpr float max_fillet_share = 0.25f;

/// \brief the sine of a round cone's taper: how far its side leans in from the near ball to the far one.
float taperSine(float near_radius, float far_radius, float length)
{
   return std::clamp((near_radius - far_radius) / std::max(length, min_axis_length_mm), -max_taper_sine, max_taper_sine);
}

/// \brief mm over the surface from the near ball's middle to the far ball's middle (see profile()).
float alongBetween(const glm::vec3& near, float near_radius, const glm::vec3& far, float far_radius)
{
   const float length = glm::length(far - near);
   const float sine = taperSine(near_radius, far_radius, length);
   return (near_radius - far_radius) * std::asin(sine) + length * std::sqrt(1.0f - sine * sine);
}

/// \brief v without its part along the unit axis, made unit length; fallback when nothing is left.
glm::vec3 across(const glm::vec3& v, const glm::vec3& axis, const glm::vec3& fallback)
{
   const glm::vec3 rest = v - axis * glm::dot(v, axis);
   const float length = glm::length(rest);
   return (length > 1e-4f) ? (rest / length) : fallback;
}

/// \brief v turned by the smallest rotation that takes the unit vector from onto the unit vector to.
glm::vec3 carried(const glm::vec3& v, const glm::vec3& from, const glm::vec3& to)
{
   const float cosine = glm::dot(from, to);
   if (cosine < -0.9999f)
   {
      return -v;
   }
   const glm::vec3 k = glm::cross(from, to);
   return v * cosine + glm::cross(k, v) + k * (glm::dot(k, v) / (1.0f + cosine));
}

/// \brief the seam of a part that starts out along axis: on the back (+y), or underneath for a part along y.
glm::vec3 startSeam(const glm::vec3& axis)
{
   return across(glm::vec3(0.0f, 1.0f, 0.0f), axis, across(glm::vec3(0.0f, 0.0f, -1.0f), axis, glm::vec3(1.0f, 0.0f, 0.0f)));
}

struct Part
{
   std::vector<int> balls;  //!< from the start ring's ball to the end ring's ball
   bool ends_on_another = false;
};

/// \brief splits the tree into parts (see the header). hosted tells for each ball whether the link to its parent
/// continues the parent's surface: a bulge, or a branch whose first ball sits inside the ball it hangs from (a hip in
/// the belly), whose own part then starts at that first ball.
std::vector<Part> partsOf(const std::vector<SkeletonBall>& balls, std::vector<bool>& hosted)
{
   const int count = static_cast<int>(balls.size());
   std::vector<std::vector<int>> children(balls.size());
   for (int i = 0; i < count; ++i)
   {
      const int parent = balls[static_cast<std::size_t>(i)].parent;
      if ((parent >= 0) && (parent < i))
      {
         children[static_cast<std::size_t>(parent)].push_back(i);
      }
   }
   const auto position = [&](int i) { return balls[static_cast<std::size_t>(i)].position; };
   std::vector<bool> inside_parent(balls.size(), false);
   std::vector<bool> is_bulge(balls.size(), false);
   for (int i = 0; i < count; ++i)
   {
      const int parent = balls[static_cast<std::size_t>(i)].parent;
      inside_parent[static_cast<std::size_t>(i)] =
         (parent >= 0) && (parent < i) && (glm::length(position(i) - position(parent)) < balls[static_cast<std::size_t>(parent)].radius);
      is_bulge[static_cast<std::size_t>(i)] = inside_parent[static_cast<std::size_t>(i)] && children[static_cast<std::size_t>(i)].empty();
   }
   hosted = is_bulge;

   const auto largestOf = [&](const std::vector<int>& candidates)
   {
      return *std::max_element(
         candidates.begin(),
         candidates.end(),
         [&](int a, int b) { return balls[static_cast<std::size_t>(a)].radius < balls[static_cast<std::size_t>(b)].radius; }
      );
   };
   std::vector<Part> parts;
   // (where a part hangs from, its first ball after that)
   std::vector<std::pair<int, int>> pending;
   // from a to b, or none where both balls stand at the same place (a ball placed twice)
   const auto direction = [](const glm::vec3& a, const glm::vec3& b) -> std::optional<glm::vec3>
   {
      const glm::vec3 offset = b - a;
      const float length = glm::length(offset);
      return (length > 1e-6f) ? std::optional<glm::vec3>(offset / length) : std::nullopt;
   };
   // the way the chain comes into its last ball, from the nearest earlier ball at another place; none for a chain of one
   const auto incomingDirection = [&](const std::vector<int>& chain) -> std::optional<glm::vec3>
   {
      for (auto it = chain.rbegin() + 1; (chain.size() > 1) && (it != chain.rend()); ++it)
      {
         if (const auto way = direction(position(*it), position(chain.back())))
         {
            return way;
         }
      }
      return std::nullopt;
   };
   const auto follow = [&](std::vector<int> chain)
   {
      while (true)
      {
         const int last = chain.back();
         std::vector<int> candidates;
         for (const int child : children[static_cast<std::size_t>(last)])
         {
            if (!is_bulge[static_cast<std::size_t>(child)])
            {
               candidates.push_back(child);
            }
         }
         if (candidates.empty())
         {
            return chain;
         }
         int next = -1;
         if (candidates.size() == 1)
         {
            next = candidates.front();
         }
         else if (const auto incoming = incomingDirection(chain); !incoming)
         {
            next = largestOf(candidates);
         }
         else
         {
            float straightest = carry_on_cosine;
            float runner_up = -1.0f;
            for (const int child : candidates)
            {
               const float cosine = glm::dot(*incoming, direction(position(last), position(child)).value_or(*incoming));
               if (cosine > straightest)
               {
                  runner_up = straightest;
                  straightest = cosine;
                  next = child;
               }
               else
               {
                  runner_up = std::max(runner_up, cosine);
               }
            }
            // a pair of children turning away alike (two ears) are sewn on as a pair: neither carries the part on, so
            // the part ends here and stays mirrored
            if ((next >= 0) && ((straightest - runner_up) < twin_cosine_difference))
            {
               next = -1;
            }
         }
         for (const int child : candidates)
         {
            if (child != next)
            {
               pending.emplace_back(last, child);
            }
         }
         if (next < 0)
         {
            return chain;
         }
         chain.push_back(next);
      }
   };

   for (int root = 0; root < count; ++root)
   {
      const int parent = balls[static_cast<std::size_t>(root)].parent;
      if ((parent >= 0) && (parent < root))
      {
         continue;
      }
      // the root's part goes on through its largest child; one of a left/right pair (two arms on a body ball) never
      // carries it on, so both of the pair get parts of their own and match
      std::vector<int> candidates;
      std::vector<int> unpaired;
      for (const int child : children[static_cast<std::size_t>(root)])
      {
         if (!is_bulge[static_cast<std::size_t>(child)])
         {
            candidates.push_back(child);
            const int mirror = mirrorOf(balls, child);
            if ((mirror < 0) || (mirror == child))
            {
               unpaired.push_back(child);
            }
         }
      }
      const int largest = unpaired.empty() ? -1 : largestOf(unpaired);
      for (const int child : candidates)
      {
         if (child != largest)
         {
            pending.emplace_back(root, child);
         }
      }
      parts.push_back({(largest < 0) ? std::vector<int>{root} : follow({root, largest}), false});
   }
   for (std::size_t i = 0; i < pending.size(); ++i)
   {
      // runs from the tip back to the ball it hangs from, or to its first ball when that sits inside the other one
      const auto [from, first] = pending[i];
      const bool starts_inside = inside_parent[static_cast<std::size_t>(first)];
      hosted[static_cast<std::size_t>(first)] = starts_inside;
      std::vector<int> chain = follow(starts_inside ? std::vector<int>{first} : std::vector<int>{from, first});
      std::reverse(chain.begin(), chain.end());
      parts.push_back({chain, true});
   }
   return parts;
}

/// \brief which link joins two balls in either order, or is the single ball given twice; -1 when none does.
int linkJoining(const std::vector<std::pair<int, int>>& pairs, int first, int second)
{
   for (std::size_t i = 0; i < pairs.size(); ++i)
   {
      if (((pairs[i].first == first) && (pairs[i].second == second)) || ((pairs[i].first == second) && (pairs[i].second == first)))
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

/// \brief true when the part's balls are the mirror images of other balls and lie on the -x side.
bool isMirrorSide(const std::vector<SkeletonBall>& balls, const Part& part)
{
   const int start = part.balls.front();
   const int mirror = mirrorOf(balls, start);
   return (mirror >= 0) && (mirror != start) && (balls[static_cast<std::size_t>(start)].position.x < 0.0f);
}

/// \brief along from the near ball's middle, the ring and how fast it grows, for a point near a link (see the shader's
/// skeletonProfile).
struct Profile
{
   float along = 0.0f;
   float ring = 0.0f;
   float ring_growth = 0.0f;
   glm::vec3 row_centre{0.0f};  //!< the plain row through the point, as a circle round the axis
   float row_radius = 0.0f;
};

/// \brief the coordinates on a ball around centre at the point, with the pole at -axis; along from its middle.
Profile ballProfile(const glm::vec3& p, const glm::vec3& centre, float radius, const glm::vec3& axis)
{
   const glm::vec3 v = p - centre;
   const float length = std::max(glm::length(v), 1e-6f);
   const float polar = std::acos(std::clamp(-glm::dot(v, axis) / length, -1.0f, 1.0f));
   const float row_radius = radius * std::sin(polar);
   return {radius * (polar - half_pi), tau * row_radius, tau * std::cos(polar), centre - axis * (radius * std::cos(polar)), row_radius};
}

Profile profile(const glm::vec3& p, const glm::vec3& near, float near_radius, const glm::vec3& far, float far_radius, const glm::vec3& axis)
{
   const float length = glm::length(far - near);
   if (length < min_axis_length_mm)
   {
      return ballProfile(p, near, near_radius, axis);
   }
   const float sine = taperSine(near_radius, far_radius, length);
   const float cosine = std::sqrt(1.0f - sine * sine);
   const glm::vec3 v = p - near;
   const float x = glm::dot(v, axis);
   const float radial = glm::length(v - axis * x);
   // how far along the cone's side, from where it touches the near ball
   const float side = (x - near_radius * sine) * cosine - (radial - near_radius * cosine) * sine;
   if (side < 0.0f)
   {
      return ballProfile(p, near, near_radius, axis);
   }
   if (side > length * cosine)
   {
      Profile far_profile = ballProfile(p, far, far_radius, axis);
      far_profile.along += alongBetween(near, near_radius, far, far_radius);
      return far_profile;
   }
   const float row_radius = near_radius * cosine - side * sine;
   return {
      near_radius * std::asin(sine) + side, tau * row_radius, -tau * sine, near + axis * (near_radius * sine + side * cosine), row_radius
   };
}

/// \brief how far the blend pushes the surface out past q, on a piece of the given part, towards the pieces of other
/// parts (see the shader's skeletonFillet).
float fillet(const std::vector<Link>& pieces, const std::vector<SurfaceLink>& records, const glm::vec3& q, int part, float blend_radius)
{
   if (blend_radius <= 0.0f)
   {
      return 0.0f;
   }
   float d = 1e30f;
   for (std::size_t i = 0; i < pieces.size(); ++i)
   {
      if (records[i].part != part)
      {
         d = std::min(d, roundCone(q, pieces[i]));
      }
   }
   const float h = std::max(blend_radius - std::abs(d), 0.0f) / blend_radius;
   const float smooth_min = std::min(0.0f, d) - h * h * blend_radius * 0.25f;
   return std::min(-smooth_min, max_fillet_share * blend_radius);
}

/// \brief the row's length and the point's share of it from the seam, the plain row pushed out by the fillet at
/// evenly spaced points round it (see the shader's skeletonBlendedRow).
std::pair<float, float> blendedRow(
   const std::vector<Link>& pieces,
   const std::vector<SurfaceLink>& records,
   const Profile& at,
   const glm::vec3& axis,
   const glm::vec3& seam,
   float around,
   int part,
   float blend_radius
)
{
   const glm::vec3 side = glm::cross(seam, axis);
   const float at_sample = around * static_cast<float>(row_samples);
   float arc = 0.0f;
   float length = 0.0f;
   float previous = 0.0f;
   for (int k = 0; k <= row_samples; ++k)
   {
      const float angle = (static_cast<float>(k) / static_cast<float>(row_samples) - 0.5f) * tau;
      const glm::vec3 direction = -(std::sin(angle) * side + std::cos(angle) * seam);
      const float radius = at.row_radius + fillet(pieces, records, at.row_centre + direction * at.row_radius, part, blend_radius);
      if (k > 0)
      {
         const float t = std::clamp(at_sample - static_cast<float>(k - 1), 0.0f, 1.0f);
         arc += t * (previous + 0.5f * t * (radius - previous));
         length += 0.5f * (previous + radius);
      }
      previous = radius;
   }
   return {length * tau / static_cast<float>(row_samples), arc / std::max(length, 1e-6f)};
}

/// \brief whether p lies on the second link's side (or, with towards_second false, the first link's side) of the plane
/// that halves the bend where two links meet at joint. Links that carry straight on have no such plane: rounding would
/// put the point on either side of it.
bool pastBend(const glm::vec3& p, const glm::vec3& joint, const glm::vec3& first_axis, const glm::vec3& second_axis, bool towards_second)
{
   const glm::vec3 bend = second_axis - first_axis;
   if (glm::dot(bend, bend) <= 1e-6f)
   {
      return false;
   }
   const float side = glm::dot(p - joint, bend);
   return towards_second ? (side > 0.0f) : (side < 0.0f);
}

/// \brief true when p lies past the circle where the round cone touches its far ball.
bool pastFar(const glm::vec3& p, const glm::vec3& near, float near_radius, const glm::vec3& far, float far_radius)
{
   const float length = glm::length(far - near);
   if (length < min_axis_length_mm)
   {
      return true;
   }
   const glm::vec3 axis = (far - near) / length;
   return glm::dot(p - near, axis) > length + far_radius * taperSine(near_radius, far_radius, length);
}
}  // namespace

std::vector<SurfaceLink> surfaceLinks(const std::vector<SkeletonBall>& balls)
{
   const std::vector<std::pair<int, int>> pairs = linkBalls(balls);
   std::vector<SurfaceLink> records(pairs.size());
   std::vector<bool> filled(pairs.size(), false);
   for (std::size_t i = 0; i < records.size(); ++i)
   {
      records[i].host = static_cast<int>(i);
   }
   std::vector<bool> hosted;
   const std::vector<Part> parts = partsOf(balls, hosted);
   const auto ball = [&](int i) -> const SkeletonBall& { return balls[static_cast<std::size_t>(i)]; };
   // the piece whose surface holds each ball: its single-ball link, or the link that arrives at it in its own part
   std::vector<int> holder(balls.size(), -1);

   for (std::size_t part_index = 0; part_index < parts.size(); ++part_index)
   {
      const Part& part = parts[part_index];
      const std::vector<int>& chain = part.balls;
      const bool mirrored = isMirrorSide(balls, part);
      std::vector<float> along_at(chain.size());
      along_at[0] = ball(chain[0]).radius * half_pi;
      for (std::size_t k = 1; k < chain.size(); ++k)
      {
         const SkeletonBall& near = ball(chain[k - 1]);
         const SkeletonBall& far = ball(chain[k]);
         along_at[k] = along_at[k - 1] + alongBetween(near.position, near.radius, far.position, far.radius);
      }
      const float part_length = along_at.back() + ball(chain.back()).radius * half_pi;

      // the direction of the part at each step, and the seam carried along it
      const std::size_t steps = std::max<std::size_t>(chain.size(), 2) - 1;
      std::vector<glm::vec3> axes(steps, glm::vec3(0.0f, 0.0f, 1.0f));
      for (std::size_t k = 0; k + 1 < chain.size(); ++k)
      {
         const glm::vec3 d = ball(chain[k + 1]).position - ball(chain[k]).position;
         axes[k] = (glm::length(d) > min_axis_length_mm) ? glm::normalize(d) : ((k > 0) ? axes[k - 1] : axes[k]);
      }
      std::vector<glm::vec3> seams(steps);
      seams[0] = startSeam(axes[0]);
      for (std::size_t k = 1; k < steps; ++k)
      {
         seams[k] = across(carried(seams[k - 1], axes[k - 1], axes[k]), axes[k], startSeam(axes[k]));
      }

      std::vector<int> step_links(steps, -1);
      for (std::size_t k = 0; k + 1 < chain.size(); ++k)
      {
         const int link = linkJoining(pairs, chain[k], chain[k + 1]);
         if ((link >= 0) && (pairs[static_cast<std::size_t>(link)].first != pairs[static_cast<std::size_t>(link)].second))
         {
            step_links[k] = link;
         }
      }
      const auto record = [&](std::size_t k, std::size_t at_ball) -> SurfaceLink
      {
         SurfaceLink entry;
         entry.part = static_cast<int>(part_index);
         entry.along_at_near = along_at[at_ball];
         entry.part_length = part_length;
         entry.axis = axes[k];
         entry.seam = seams[k];
         entry.mirrored = mirrored;
         return entry;
      };
      for (std::size_t k = 0; k < steps; ++k)
      {
         const int link = step_links[k];
         if (link < 0)
         {
            continue;
         }
         SurfaceLink entry = record(k, k);
         entry.near_is_second = (pairs[static_cast<std::size_t>(link)].second == chain[k]);
         entry.previous = (k > 0) ? step_links[k - 1] : -1;
         entry.next = (k + 1 < steps) ? step_links[k + 1] : -1;
         entry.far_belongs_to_another = part.ends_on_another && (k + 2 == chain.size());
         entry.host = link;
         records[static_cast<std::size_t>(link)] = entry;
         filled[static_cast<std::size_t>(link)] = true;
         if (!entry.far_belongs_to_another)
         {
            holder[static_cast<std::size_t>(chain[k + 1])] = link;
         }
         if ((k == 0) && (holder[static_cast<std::size_t>(chain[0])] < 0))
         {
            holder[static_cast<std::size_t>(chain[0])] = link;
         }
      }
      // single-ball pieces of the part: the root ball, or a ball that holds its parent
      for (std::size_t k = 0; k < chain.size(); ++k)
      {
         if (part.ends_on_another && (k + 1 == chain.size()))
         {
            continue;
         }
         const int link = linkJoining(pairs, chain[k], chain[k]);
         if (link < 0)
         {
            continue;
         }
         SurfaceLink entry = record(std::min(k, steps - 1), k);
         entry.host = link;
         records[static_cast<std::size_t>(link)] = entry;
         filled[static_cast<std::size_t>(link)] = true;
         holder[static_cast<std::size_t>(chain[k])] = link;
      }
   }

   // a hosted link continues the surface of the piece that holds its parent ball
   for (std::size_t i = 0; i < pairs.size(); ++i)
   {
      const int child = pairs[i].second;
      if (filled[i] || !hosted[static_cast<std::size_t>(child)])
      {
         continue;
      }
      const int host = holder[static_cast<std::size_t>(ball(child).parent)];
      if (host >= 0)
      {
         records[i] = records[static_cast<std::size_t>(host)];
         filled[i] = true;
      }
   }
   // anything left (a piece no part reaches) is a part of its own
   int next_part = static_cast<int>(parts.size());
   for (std::size_t i = 0; i < pairs.size(); ++i)
   {
      if (filled[i])
      {
         continue;
      }
      const SkeletonBall& first = ball(pairs[i].first);
      const SkeletonBall& second = ball(pairs[i].second);
      SurfaceLink& entry = records[i];
      entry.part = next_part++;
      entry.along_at_near = first.radius * half_pi;
      entry.part_length =
         entry.along_at_near + alongBetween(first.position, first.radius, second.position, second.radius) + second.radius * half_pi;
      const glm::vec3 d = second.position - first.position;
      entry.axis = (glm::length(d) > min_axis_length_mm) ? glm::normalize(d) : glm::vec3(0.0f, 0.0f, 1.0f);
      entry.seam = startSeam(entry.axis);
   }
   return records;
}

SurfacePoint surfaceCoordinates(const std::vector<SkeletonBall>& balls, const glm::vec3& p, float blend_radius)
{
   const std::vector<Link> pieces = links(balls);
   const std::vector<SurfaceLink> records = surfaceLinks(balls);
   if (pieces.empty())
   {
      return {};
   }
   const auto ends = [&](int i)
   {
      const Link& link = pieces[static_cast<std::size_t>(i)];
      const bool flip = records[static_cast<std::size_t>(i)].near_is_second;
      return std::pair{
         flip ? std::pair{link.b, link.rb} : std::pair{link.a, link.ra}, flip ? std::pair{link.a, link.ra} : std::pair{link.b, link.rb}
      };
   };
   const auto axisOf = [&](int i)
   {
      const auto [near, far] = ends(i);
      const glm::vec3 d = far.first - near.first;
      return (glm::length(d) > min_axis_length_mm) ? glm::normalize(d) : records[static_cast<std::size_t>(i)].axis;
   };

   // the nearest piece; a ball that ends a part where it hangs from another counts for that other part
   int nearest = 0;
   float best = 1e30f;
   for (std::size_t i = 0; i < pieces.size(); ++i)
   {
      float d = roundCone(p, pieces[i]);
      const auto [near, far] = ends(static_cast<int>(i));
      if (records[i].far_belongs_to_another && pastFar(p, near.first, near.second, far.first, far.second))
      {
         d += foreign_ball_margin_mm;
      }
      if (d < best)
      {
         best = d;
         nearest = static_cast<int>(i);
      }
   }
   int i = records[static_cast<std::size_t>(nearest)].host;
   // within the part, the link on p's side of the plane that halves the bend at each end, so rows meet there
   const SurfaceLink& here = records[static_cast<std::size_t>(i)];
   if ((here.previous >= 0) && pastBend(p, ends(i).first.first, axisOf(here.previous), axisOf(i), false))
   {
      i = here.previous;
   }
   else if ((here.next >= 0) && pastBend(p, ends(i).second.first, axisOf(i), axisOf(here.next), true))
   {
      i = here.next;
   }
   const SurfaceLink& record = records[static_cast<std::size_t>(i)];
   const auto [near, far] = ends(i);
   const glm::vec3 axis = axisOf(i);
   const Profile at = profile(p, near.first, near.second, far.first, far.second, axis);
   const glm::vec3 seam = across(carried(record.seam, record.axis, axis), axis, startSeam(axis));
   const glm::vec3 v = p - near.first;
   float around = std::atan2(-glm::dot(v, glm::cross(seam, axis)), -glm::dot(v, seam)) / tau + 0.5f;
   around -= std::floor(around);
   const auto [ring, share] = blendedRow(pieces, records, at, axis, seam, around, record.part, blend_radius);
   around = share;
   if (record.mirrored)
   {
      around = 1.0f - around;
      around -= std::floor(around);
   }
   return {record.part, record.along_at_near + at.along, record.part_length, around, ring, at.ring_growth};
}
}  // namespace skeleton
