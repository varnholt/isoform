#include "core/outlinetangents.h"

#include <algorithm>
#include <functional>
#include <glm/geometric.hpp>

#include "core/outlinecurve.h"
#include "core/parameter.h"

namespace
{
constexpr float tiny_length = 1e-4f;  // mm
constexpr float third = 1.0f / 3.0f;
constexpr float two_thirds = 2.0f / 3.0f;  // degree elevation: a quadratic's handle seen from either end

int wrap(int index, int count)
{
   return ((index % count) + count) % count;
}

bool isHandle(const std::vector<glm::vec3>& points, int index)
{
   return points[static_cast<std::size_t>(wrap(index, static_cast<int>(points.size())))].z == outlinecurve::handle;
}

glm::vec2 at(const std::vector<glm::vec3>& points, int index)
{
   return glm::vec2(points[static_cast<std::size_t>(wrap(index, static_cast<int>(points.size())))]);
}

void place(std::vector<glm::vec3>& points, int index, const glm::vec2& position)
{
   auto& point = points[static_cast<std::size_t>(index)];
   point.x = position.x;
   point.y = position.y;
}

glm::vec2 direction(const glm::vec2& v, const glm::vec2& fallback)
{
   const float length = glm::length(v);
   return (length > tiny_length) ? v / length : fallback;
}

/// \brief inserts handles at position and returns the point index after the insert moved it.
int insertHandles(std::vector<glm::vec3>& points, int position, std::initializer_list<glm::vec2> handles, int index)
{
   auto where = points.begin() + position;
   for (const auto& handle : handles)
   {
      where = points.insert(where, glm::vec3(handle, outlinecurve::handle)) + 1;
   }
   return (position <= index) ? index + static_cast<int>(handles.size()) : index;
}

/// \brief the direction the outline runs through the point at index: the tangent of the circle through it and the
/// two entries next to it (handles or points), as for a smooth point.
glm::vec2 throughDirection(const std::vector<glm::vec3>& points, int index)
{
   const glm::vec2 here = at(points, index);
   const glm::vec2 e0 = here - at(points, index - 1);
   const glm::vec2 e1 = at(points, index + 1) - here;
   const float l0 = std::max(glm::length(e0), tiny_length);
   const float l1 = std::max(glm::length(e1), tiny_length);
   return direction(e0 * (l1 / l0) + e1 * (l0 / l1), direction(e1, {1.0f, 0.0f}));
}

/// \brief gives the point at index an owned handle on one side; returns the point's new index.
int addSide(std::vector<glm::vec3>& points, int index, int side)
{
   const int count = static_cast<int>(points.size());
   const glm::vec2 here = at(points, index);
   if (outlinetangents::ownHandle(points, index, side) >= 0)
   {
      return index;
   }
   if (side > 0)
   {
      const int next = wrap(index + 1, count);
      if (isHandle(points, next))
      {
         // a quadratic edge: its handle seen from either end gives the two handles of the same curve
         const glm::vec2 handle = at(points, next);
         const glm::vec2 far = at(points, index + 2);
         place(points, next, here + two_thirds * (handle - here));
         return insertHandles(points, next + 1, {far + two_thirds * (handle - far)}, index);
      }
      const glm::vec2 far = at(points, next);
      return insertHandles(points, index + 1, {here + third * (far - here), here + two_thirds * (far - here)}, index);
   }
   const int previous = wrap(index - 1, count);
   if (isHandle(points, previous))
   {
      const glm::vec2 handle = at(points, previous);
      const glm::vec2 far = at(points, index - 2);
      place(points, previous, far + two_thirds * (handle - far));
      return insertHandles(points, previous + 1, {here + two_thirds * (handle - here)}, index);
   }
   const glm::vec2 far = at(points, previous);
   return insertHandles(points, (index == 0) ? count : index, {far + third * (here - far), far + two_thirds * (here - far)}, index);
}
}  // namespace

namespace outlinetangents
{
bool hasTangents(const std::vector<glm::vec3>& points, int index)
{
   const int count = static_cast<int>(points.size());
   if ((index < 0) || (index >= count) || isHandle(points, index))
   {
      return false;
   }
   return isHandle(points, index - 1) || isHandle(points, index + 1);
}

int ownHandle(const std::vector<glm::vec3>& points, int index, int side)
{
   const int count = static_cast<int>(points.size());
   if ((count < 4) || (index < 0) || (index >= count) || isHandle(points, index))
   {
      return -1;
   }
   const int step = (side > 0) ? 1 : -1;
   return (isHandle(points, index + step) && isHandle(points, index + 2 * step)) ? wrap(index + step, count) : -1;
}

int addTangents(std::vector<glm::vec3>& points, int index)
{
   const int count = static_cast<int>(points.size());
   if ((index < 0) || (index >= count) || isHandle(points, index))
   {
      return -1;
   }
   const auto needed = [&](int side)
   {
      if (ownHandle(points, index, side) >= 0)
      {
         return 0;
      }
      return isHandle(points, index + side) ? 1 : 2;
   };
   if (count + needed(1) + needed(-1) > max_list_points)
   {
      return -1;
   }
   const glm::vec2 tangent = throughDirection(points, index);
   index = addSide(points, index, 1);
   index = addSide(points, index, -1);
   const glm::vec2 here = at(points, index);
   const int incoming = ownHandle(points, index, -1);
   const int outgoing = ownHandle(points, index, 1);
   place(points, incoming, here - tangent * glm::length(at(points, incoming) - here));
   place(points, outgoing, here + tangent * glm::length(at(points, outgoing) - here));
   points[static_cast<std::size_t>(index)].z = outlinecurve::smooth;
   return index;
}

int removeTangents(std::vector<glm::vec3>& points, int index)
{
   const int count = static_cast<int>(points.size());
   if ((index < 0) || (index >= count) || isHandle(points, index))
   {
      return index;
   }
   std::vector<int> handles;
   for (const int side : {1, -1})
   {
      const int owned = ownHandle(points, index, side);
      if (owned >= 0)
      {
         // the far handle stays only when the point at the other end keeps a smooth tangent with it
         handles.push_back(owned);
         if (!outlinecurve::isSmooth(points[static_cast<std::size_t>(wrap(owned + 2 * side, count))]))
         {
            handles.push_back(wrap(owned + side, count));
         }
      }
      else if (isHandle(points, index + side))
      {
         handles.push_back(wrap(index + side, count));
      }
   }
   std::ranges::sort(handles, std::greater<>());
   const auto last = std::ranges::unique(handles);
   handles.erase(last.begin(), last.end());
   if (count - static_cast<int>(handles.size()) < min_list_points)
   {
      // too few points would be left: the handles become corners of their own
      for (const int handle : handles)
      {
         points[static_cast<std::size_t>(handle)].z = 0.0f;
      }
   }
   else
   {
      for (const int handle : handles)
      {
         points.erase(points.begin() + handle);
         index -= (handle < index) ? 1 : 0;
      }
   }
   points[static_cast<std::size_t>(index)].z = 0.0f;
   return index;
}

void alignTangents(std::vector<glm::vec3>& points, int index)
{
   const int incoming = ownHandle(points, index, -1);
   const int outgoing = ownHandle(points, index, 1);
   if ((incoming < 0) || (outgoing < 0))
   {
      return;
   }
   const glm::vec2 here = at(points, index);
   const glm::vec2 out = at(points, outgoing) - here;
   const glm::vec2 in = at(points, incoming) - here;
   const glm::vec2 fallback = direction(out, {1.0f, 0.0f});
   const glm::vec2 tangent = direction(direction(out, fallback) - direction(in, -fallback), fallback);
   place(points, incoming, here - tangent * glm::length(in));
   place(points, outgoing, here + tangent * glm::length(out));
}

void followHandle(std::vector<glm::vec3>& points, int index)
{
   const int count = static_cast<int>(points.size());
   if ((index < 0) || (index >= count) || !isHandle(points, index))
   {
      return;
   }
   int owner = -1;
   int other = -1;
   if (!isHandle(points, index - 1) && isHandle(points, index + 1))
   {
      owner = wrap(index - 1, count);
      other = ownHandle(points, owner, -1);
   }
   else if (!isHandle(points, index + 1) && isHandle(points, index - 1))
   {
      owner = wrap(index + 1, count);
      other = ownHandle(points, owner, 1);
   }
   if ((other < 0) || (other == index) || !outlinecurve::isSmooth(points[static_cast<std::size_t>(owner)]))
   {
      return;
   }
   const glm::vec2 here = at(points, owner);
   const glm::vec2 away = direction(here - at(points, index), {0.0f, 0.0f});
   if (glm::dot(away, away) > 0.0f)
   {
      place(points, other, here + away * glm::length(at(points, other) - here));
   }
}

void movePoint(std::vector<glm::vec3>& points, int index, const glm::vec2& position)
{
   const int count = static_cast<int>(points.size());
   if ((index < 0) || (index >= count))
   {
      return;
   }
   const glm::vec2 delta = position - at(points, index);
   place(points, index, position);
   if (isHandle(points, index))
   {
      return;
   }
   for (const int side : {1, -1})
   {
      const int owned = ownHandle(points, index, side);
      if (owned >= 0)
      {
         place(points, owned, at(points, owned) + delta);
      }
   }
}
}  // namespace outlinetangents
