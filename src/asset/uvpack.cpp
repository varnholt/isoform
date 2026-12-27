#include "asset/uvpack.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>

namespace
{
// halving the scale range this often leaves it closer than a thousandth of a pixel per chart side
constexpr int scale_bisection_steps = 24;

struct Rect
{
   int x = 0;
   int y = 0;
   int width = 0;
   int height = 0;
};

bool contains(const Rect& outer, const Rect& inner)
{
   return (inner.x >= outer.x) && (inner.y >= outer.y) && ((inner.x + inner.width) <= (outer.x + outer.width)) &&
          ((inner.y + inner.height) <= (outer.y + outer.height));
}

bool overlaps(const Rect& a, const Rect& b)
{
   return (a.x < (b.x + b.width)) && (b.x < (a.x + a.width)) && (a.y < (b.y + b.height)) && (b.y < (a.y + a.height));
}

float cross(const glm::vec2& o, const glm::vec2& a, const glm::vec2& b)
{
   return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

/// the convex hull, counter-clockwise (Andrew's monotone chain)
std::vector<glm::vec2> convexHull(std::vector<glm::vec2> points)
{
   std::ranges::sort(points, [](const glm::vec2& a, const glm::vec2& b) { return (a.x < b.x) || ((a.x == b.x) && (a.y < b.y)); });
   if (points.size() < 3)
   {
      return points;
   }
   std::vector<glm::vec2> hull(2 * points.size());
   std::size_t k = 0;
   for (const auto& p : points)
   {
      while ((k >= 2) && (cross(hull[k - 2], hull[k - 1], p) <= 0.0f))
      {
         --k;
      }
      hull[k++] = p;
   }
   for (std::size_t i = points.size() - 1, lower = k + 1; i-- > 0;)
   {
      while ((k >= lower) && (cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0f))
      {
         --k;
      }
      hull[k++] = points[i];
   }
   hull.resize(k - 1);
   return hull;
}

/// the angle that turns the points' smallest bounding rectangle onto the axes: one of its sides lies on a hull edge
float smallestRectangleAngle(const std::vector<glm::vec2>& points)
{
   const auto hull = convexHull(points);
   float best_area = std::numeric_limits<float>::max();
   float best_angle = 0.0f;
   for (std::size_t i = 0; i < hull.size(); ++i)
   {
      const glm::vec2 edge = hull[(i + 1) % hull.size()] - hull[i];
      const float length = glm::length(edge);
      if (length <= 0.0f)
      {
         continue;
      }
      const glm::vec2 u = edge / length;
      const glm::vec2 v(-u.y, u.x);
      glm::vec2 low(std::numeric_limits<float>::max());
      glm::vec2 high(std::numeric_limits<float>::lowest());
      for (const auto& p : hull)
      {
         const glm::vec2 q(glm::dot(p, u), glm::dot(p, v));
         low = glm::min(low, q);
         high = glm::max(high, q);
      }
      const float area = (high.x - low.x) * (high.y - low.y);
      if (area < best_area)
      {
         best_area = area;
         best_angle = std::atan2(u.y, u.x);
      }
   }
   return best_angle;
}

/// a chart turned onto its smallest rectangle, which runs from 0 to size in millimetres
struct Chart
{
   std::vector<std::uint32_t> vertices;
   std::vector<glm::vec2> points;
   glm::vec2 size{0.0f};
};

struct Placement
{
   Rect rect;  //!< padding included
   bool turned = false;
};

/// MaxRects with the best short side fit rule (Jylänki, "A Thousand Ways to Pack the Bin")
class MaxRects
{
public:
   explicit MaxRects(int side) : _free{{0, 0, side, side}}
   {
   }

   std::optional<Placement> place(int width, int height)
   {
      std::optional<Placement> best;
      int best_short = std::numeric_limits<int>::max();
      int best_long = std::numeric_limits<int>::max();
      for (const auto& space : _free)
      {
         for (const bool turned : {false, true})
         {
            const int w = turned ? height : width;
            const int h = turned ? width : height;
            if ((w > space.width) || (h > space.height))
            {
               continue;
            }
            const int left_x = space.width - w;
            const int left_y = space.height - h;
            const int short_side = std::min(left_x, left_y);
            const int long_side = std::max(left_x, left_y);
            if ((short_side < best_short) || ((short_side == best_short) && (long_side < best_long)))
            {
               best_short = short_side;
               best_long = long_side;
               best = Placement{{space.x, space.y, w, h}, turned};
            }
         }
      }
      if (best)
      {
         occupy(best->rect);
      }
      return best;
   }

private:
   void occupy(const Rect& used)
   {
      std::vector<Rect> next;
      for (const auto& space : _free)
      {
         if (!overlaps(space, used))
         {
            next.push_back(space);
            continue;
         }
         if (used.x > space.x)
         {
            next.push_back({space.x, space.y, used.x - space.x, space.height});
         }
         if ((used.x + used.width) < (space.x + space.width))
         {
            next.push_back({used.x + used.width, space.y, space.x + space.width - used.x - used.width, space.height});
         }
         if (used.y > space.y)
         {
            next.push_back({space.x, space.y, space.width, used.y - space.y});
         }
         if ((used.y + used.height) < (space.y + space.height))
         {
            next.push_back({space.x, used.y + used.height, space.width, space.y + space.height - used.y - used.height});
         }
      }
      // spaces inside other spaces add nothing
      _free.clear();
      for (std::size_t i = 0; i < next.size(); ++i)
      {
         bool inside = false;
         for (std::size_t j = 0; (j < next.size()) && !inside; ++j)
         {
            inside = (i != j) && contains(next[j], next[i]) && (!contains(next[i], next[j]) || (j < i));
         }
         if (!inside)
         {
            _free.push_back(next[i]);
         }
      }
   }

   std::vector<Rect> _free;
};

glm::ivec2 paddedSize(const Chart& chart, float scale, int padding)
{
   return glm::ivec2(glm::ceil(chart.size * scale)) + glm::ivec2(2 * padding);
}

std::optional<std::vector<Placement>>
placeAll(const std::vector<Chart>& charts, const std::vector<std::size_t>& order, float scale, const UvPackOptions& options)
{
   MaxRects bin(options.resolution);
   std::vector<Placement> placements(charts.size());
   for (const auto index : order)
   {
      const auto size = paddedSize(charts[index], scale, options.padding);
      const auto placed = bin.place(size.x, size.y);
      if (!placed)
      {
         return std::nullopt;
      }
      placements[index] = *placed;
   }
   return placements;
}
}  // namespace

std::optional<UvPacking> packCharts(
   std::vector<glm::vec2>& uvs,
   const std::vector<std::uint32_t>& vertex_chart,
   std::uint32_t chart_count,
   const std::vector<std::uint32_t>& indices,
   const UvPackOptions& options
)
{
   std::vector<Chart> charts(chart_count);
   for (std::uint32_t v = 0; v < vertex_chart.size(); ++v)
   {
      if (vertex_chart[v] != unpacked_chart)
      {
         charts[vertex_chart[v]].vertices.push_back(v);
      }
   }
   std::vector<std::size_t> order;
   double chart_area = 0.0;
   for (std::size_t c = 0; c < charts.size(); ++c)
   {
      auto& chart = charts[c];
      if (chart.vertices.empty())
      {
         continue;
      }
      for (const auto v : chart.vertices)
      {
         chart.points.push_back(uvs[v]);
      }
      const float angle = smallestRectangleAngle(chart.points);
      const glm::vec2 u(std::cos(angle), std::sin(angle));
      const glm::vec2 w(-u.y, u.x);
      glm::vec2 low(std::numeric_limits<float>::max());
      for (auto& p : chart.points)
      {
         p = glm::vec2(glm::dot(p, u), glm::dot(p, w));
         low = glm::min(low, p);
      }
      for (auto& p : chart.points)
      {
         p -= low;
         chart.size = glm::max(chart.size, p);
      }
      chart_area += static_cast<double>(chart.size.x) * chart.size.y;
      order.push_back(c);
   }
   UvPacking packing;
   packing.rects.resize(chart_count);
   if (order.empty())
   {
      return packing;
   }
   // largest first, the order MaxRects packs best in
   std::ranges::stable_sort(
      order, [&](std::size_t a, std::size_t b) { return (charts[a].size.x * charts[a].size.y) > (charts[b].size.x * charts[b].size.y); }
   );

   // the charts' rectangles cannot cover more than the texture, which bounds the scale from above
   const auto side = static_cast<float>(options.resolution);
   float high = side / static_cast<float>(std::sqrt(std::max(chart_area, 1e-12)));
   float low = 0.0f;
   std::optional<std::vector<Placement>> placements = placeAll(charts, order, high, options);
   if (placements)
   {
      low = high;
   }
   for (int step = 0; (step < scale_bisection_steps) && (low < high); ++step)
   {
      const float middle = 0.5f * (low + high);
      if (auto tried = placeAll(charts, order, middle, options))
      {
         low = middle;
         placements = std::move(tried);
      }
      else
      {
         high = middle;
      }
   }
   if (!placements || (low <= 0.0f))
   {
      return std::nullopt;
   }

   packing.texels_per_mm = low;
   for (const auto c : order)
   {
      const auto& chart = charts[c];
      const auto& placement = (*placements)[c];
      packing.rects[c] = UvPackedRect{
         {placement.rect.x, placement.rect.y}, {placement.rect.x + placement.rect.width, placement.rect.y + placement.rect.height}
      };
      const glm::vec2 corner(
         static_cast<float>(placement.rect.x + options.padding), static_cast<float>(placement.rect.y + options.padding)
      );
      for (std::size_t i = 0; i < chart.vertices.size(); ++i)
      {
         const auto& p = chart.points[i];
         const glm::vec2 placed = placement.turned ? glm::vec2(p.y, chart.size.x - p.x) : p;
         uvs[chart.vertices[i]] = (corner + placed * low) / side;
      }
   }
   for (std::size_t i = 0; (i + 2) < indices.size(); i += 3)
   {
      if (vertex_chart[indices[i]] == unpacked_chart)
      {
         continue;
      }
      const auto& a = uvs[indices[i]];
      packing.fill += 0.5 * std::abs(static_cast<double>(cross(a, uvs[indices[i + 1]], uvs[indices[i + 2]])));
   }
   return packing;
}
