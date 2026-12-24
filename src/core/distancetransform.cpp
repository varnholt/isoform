#include "core/distancetransform.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

#include "core/parallelfor.h"

namespace
{
/// \brief squared distances along one line of samples, the lower envelope of the parabolas (i - j)^2 + f[j]
void squaredDistanceLine(const std::vector<float>& f, std::vector<float>& out, std::vector<int>& hull, std::vector<float>& bounds)
{
   constexpr float far = std::numeric_limits<float>::max();
   const int n = static_cast<int>(f.size());
   hull.assign(static_cast<std::size_t>(n), 0);
   bounds.assign(static_cast<std::size_t>(n) + 1, 0.0f);
   const auto at = [&](int i) { return f[static_cast<std::size_t>(i)]; };
   int k = -1;
   for (int q = 0; q < n; ++q)
   {
      if (at(q) >= far)
      {
         continue;
      }
      float crossing = -far;
      while (k >= 0)
      {
         const int v = hull[static_cast<std::size_t>(k)];
         crossing = ((at(q) + static_cast<float>(q) * q) - (at(v) + static_cast<float>(v) * v)) / static_cast<float>(2 * (q - v));
         if (crossing > bounds[static_cast<std::size_t>(k)])
         {
            break;
         }
         --k;
      }
      ++k;
      hull[static_cast<std::size_t>(k)] = q;
      bounds[static_cast<std::size_t>(k)] = (k == 0) ? -far : crossing;
      bounds[static_cast<std::size_t>(k) + 1] = far;
   }
   if (k < 0)
   {
      std::fill(out.begin(), out.end(), far);
      return;
   }
   int j = 0;
   for (int q = 0; q < n; ++q)
   {
      while (bounds[static_cast<std::size_t>(j) + 1] < static_cast<float>(q))
      {
         ++j;
      }
      const int v = hull[static_cast<std::size_t>(j)];
      out[static_cast<std::size_t>(q)] = static_cast<float>(q - v) * static_cast<float>(q - v) + at(v);
   }
}
}  // namespace

namespace distancetransform
{
float far()
{
   return std::numeric_limits<float>::max();
}

void squaredDistances(std::vector<float>& squared, const glm::ivec3& size)
{
   const std::array<std::size_t, 3> strides{1, static_cast<std::size_t>(size.x), static_cast<std::size_t>(size.x) * size.y};
   // one axis after the other: the distance along x, then the nearest of those along y, then along z
   for (int axis = 0; axis < 3; ++axis)
   {
      const int length = size[axis];
      const int across = size[(axis + 1) % 3];
      const std::size_t stride = strides[static_cast<std::size_t>(axis)];
      const std::size_t across_stride = strides[static_cast<std::size_t>((axis + 1) % 3)];
      const std::size_t plane_stride = strides[static_cast<std::size_t>((axis + 2) % 3)];
      parallelFor(
         static_cast<std::size_t>(size[(axis + 2) % 3]),
         [&](std::size_t plane)
         {
            std::vector<float> line(static_cast<std::size_t>(length));
            std::vector<float> out(line.size());
            std::vector<int> hull;
            std::vector<float> bounds;
            for (int a = 0; a < across; ++a)
            {
               const std::size_t first = across_stride * static_cast<std::size_t>(a) + plane_stride * plane;
               for (int i = 0; i < length; ++i)
               {
                  line[static_cast<std::size_t>(i)] = squared[first + stride * static_cast<std::size_t>(i)];
               }
               squaredDistanceLine(line, out, hull, bounds);
               for (int i = 0; i < length; ++i)
               {
                  squared[first + stride * static_cast<std::size_t>(i)] = out[static_cast<std::size_t>(i)];
               }
            }
         }
      );
   }
}
}  // namespace distancetransform
