#include "asset/uvpack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <numeric>
#include <optional>
#include <random>
#include <thread>

#include "core/parallelfor.h"

namespace
{
// halving the scale range this often leaves it within a ten-thousandth of the best scale
constexpr int scale_bisection_steps = 14;
// how many orders of the charts are packed side by side, and the seed of their shuffles
constexpr std::size_t order_count = 24;
constexpr std::uint32_t packing_seed = 1;
// the largest texture side the occupancy tables can index, and what they cost a texel
constexpr int max_side = std::numeric_limits<std::uint16_t>::max();
constexpr std::size_t occupancy_bytes_per_texel = 2 * sizeof(std::uint16_t);
// how much memory the orders packed side by side may hold at once
constexpr std::size_t occupancy_budget = std::size_t{512} << 20;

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
   std::vector<std::uint32_t> triangles;  //!< three indices into points each
   glm::vec2 size{0.0f};
};

// the turns a chart is tried in: quarter turns (eighth turns packed no better)
constexpr int orientation_count = 4;

/// a chart's points turned by steps of a 1 / orientation_count turn, moved to start at 0
struct Orientation
{
   std::vector<glm::vec2> points;
   glm::vec2 size{0.0f};
};

Orientation oriented(const Chart& chart, int steps)
{
   const float angle = glm::two_pi<float>() * static_cast<float>(steps) / orientation_count;
   const glm::vec2 u(std::cos(angle), std::sin(angle));
   const glm::vec2 w(-u.y, u.x);
   Orientation result;
   glm::vec2 low(std::numeric_limits<float>::max());
   for (const auto& p : chart.points)
   {
      result.points.emplace_back(glm::dot(p, u), glm::dot(p, w));
      low = glm::min(low, result.points.back());
   }
   for (auto& p : result.points)
   {
      p -= low;
      result.size = glm::max(result.size, p);
   }
   return result;
}

/// a run of claimed texels in one row, from first to last (exclusive)
struct Span
{
   int first = 0;
   int last = 0;
};

/// the texels a chart claims at one scale and turn, grown by the padding, as runs per row
struct Mask
{
   int width = 0;
   int height = 0;
   std::vector<std::vector<Span>> rows;
};

/// how far a texel's centre may lie outside a triangle while the texel still touches it (half its diagonal)
constexpr float texel_reach = 0.7072f;

Mask rasterMask(const Chart& chart, const Orientation& orientation, float scale, int padding)
{
   const glm::ivec2 inner = glm::ivec2(glm::ceil(orientation.size * scale)) + glm::ivec2(1);
   Mask mask{inner.x + 2 * padding, inner.y + 2 * padding, {}};
   std::vector<std::uint8_t> covered(static_cast<std::size_t>(mask.width) * mask.height, 0);
   const glm::vec2 offset(static_cast<float>(padding));
   for (std::size_t i = 0; (i + 2) < chart.triangles.size(); i += 3)
   {
      std::array<glm::vec2, 3> c{};
      for (std::size_t k = 0; k < 3; ++k)
      {
         c[k] = offset + scale * orientation.points[chart.triangles[i + k]];
      }
      const float orientation = (cross(c[0], c[1], c[2]) < 0.0f) ? -1.0f : 1.0f;
      const glm::ivec2 low = glm::max(glm::ivec2(glm::floor(glm::min(c[0], glm::min(c[1], c[2])) - texel_reach)), glm::ivec2(0));
      const glm::ivec2 high =
         glm::min(glm::ivec2(glm::floor(glm::max(c[0], glm::max(c[1], c[2])) + texel_reach)), glm::ivec2(mask.width - 1, mask.height - 1));
      for (int y = low.y; y <= high.y; ++y)
      {
         for (int x = low.x; x <= high.x; ++x)
         {
            const glm::vec2 p(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            bool inside = true;
            for (std::size_t k = 0; (k < 3) && inside; ++k)
            {
               const glm::vec2& a = c[k];
               const glm::vec2& b = c[(k + 1) % 3];
               const float length = glm::length(b - a);
               inside = (length <= 0.0f) || ((orientation * cross(a, b, p) / length) >= -texel_reach);
            }
            if (inside)
            {
               covered[static_cast<std::size_t>(y) * mask.width + x] = 1;
            }
         }
      }
   }
   // grow by the padding: a texel within padding texels (along both axes) of a covered one is claimed too
   const auto grow = [&](int count, int stride, int lines, int line_stride)
   {
      for (int line = 0; line < lines; ++line)
      {
         std::vector<std::uint8_t> source(static_cast<std::size_t>(count));
         for (int i = 0; i < count; ++i)
         {
            source[static_cast<std::size_t>(i)] =
               covered[static_cast<std::size_t>(line) * line_stride + static_cast<std::size_t>(i) * stride];
         }
         for (int i = 0; i < count; ++i)
         {
            std::uint8_t claimed = 0;
            for (int j = std::max(0, i - padding); (j <= std::min(count - 1, i + padding)) && (claimed == 0); ++j)
            {
               claimed = source[static_cast<std::size_t>(j)];
            }
            covered[static_cast<std::size_t>(line) * line_stride + static_cast<std::size_t>(i) * stride] = claimed;
         }
      }
   };
   grow(mask.width, 1, mask.height, mask.width);
   grow(mask.height, mask.width, mask.width, 1);
   mask.rows.resize(static_cast<std::size_t>(mask.height));
   for (int y = 0; y < mask.height; ++y)
   {
      for (int x = 0; x < mask.width; ++x)
      {
         if (covered[static_cast<std::size_t>(y) * mask.width + x] == 0)
         {
            continue;
         }
         auto& row = mask.rows[static_cast<std::size_t>(y)];
         if (!row.empty() && (row.back().last == x))
         {
            ++row.back().last;
         }
         else
         {
            row.push_back({x, x + 1});
         }
      }
   }
   return mask;
}

/// the texture's claimed texels: for each texel, the next claimed and the next free one in its row answer "does this
/// run fit here, and if not, how far must it move" in one step. A texel is claimed when it is its own next claimed one,
/// so the two tables are all there is: four bytes a texel
class Occupancy
{
public:
   explicit Occupancy(int side)
       : _side(side), _next_claimed(static_cast<std::size_t>(side) * side, static_cast<Texel>(side)), _next_free(_next_claimed.size())
   {
      for (int y = 0; y < side; ++y)
      {
         std::iota(&_next_free[index(0, y)], &_next_free[index(0, y)] + side, Texel{0});
      }
   }

   /// the leftmost x at or after x where the mask fits on row y, or nothing
   std::optional<int> fitInRow(const Mask& mask, int x, int y) const
   {
      int colliding_row = 0;
      while ((x + mask.width) <= _side)
      {
         const int moved = firstMove(mask, x, y, colliding_row);
         if (moved == x)
         {
            return x;
         }
         x = moved;
      }
      return std::nullopt;
   }

   void claim(const Mask& mask, int x, int y)
   {
      for (int r = 0; r < mask.height; ++r)
      {
         const auto& spans = mask.rows[static_cast<std::size_t>(r)];
         if (spans.empty())
         {
            continue;
         }
         for (const auto& span : spans)
         {
            for (int i = x + span.first; i < (x + span.last); ++i)
            {
               _next_claimed[index(i, y + r)] = static_cast<Texel>(i);
            }
         }
         updateRow(y + r, x + spans.back().last);
      }
   }

private:
   // a texture side is at most max_side texels, so a column fits into 16 bits
   using Texel = std::uint16_t;

   std::size_t index(int x, int y) const
   {
      return static_cast<std::size_t>(y) * _side + x;
   }

   bool claimed(int x, int y) const
   {
      return _next_claimed[index(x, y)] == x;
   }

   /// x when the mask fits there, else the next x where the first run that collides is past what it hit; the rows are
   /// tried from the one that collided last, which mostly collides again
   int firstMove(const Mask& mask, int x, int y, int& colliding_row) const
   {
      for (int i = 0; i < mask.height; ++i)
      {
         const int r = (colliding_row + i) % mask.height;
         for (const auto& span : mask.rows[static_cast<std::size_t>(r)])
         {
            const int hit = _next_claimed[index(x + span.first, y + r)];
            if (hit < (x + span.last))
            {
               colliding_row = r;
               return _next_free[index(hit, y + r)] - span.first;
            }
         }
      }
      return x;
   }

   /// recomputes row y's tables left of end, where its claimed texels changed; the texels from end on are as they were
   void updateRow(int y, int end)
   {
      int next_claimed = _side;
      int next_free = _side;
      if (end < _side)
      {
         next_claimed = claimed(end, y) ? end : _next_claimed[index(end, y)];
         next_free = claimed(end, y) ? _next_free[index(end, y)] : end;
      }
      for (int x = end - 1; x >= 0; --x)
      {
         if (claimed(x, y))
         {
            next_claimed = x;
         }
         else
         {
            next_free = x;
         }
         _next_claimed[index(x, y)] = static_cast<Texel>(next_claimed);
         _next_free[index(x, y)] = static_cast<Texel>(next_free);
      }
   }

   int _side = 0;
   std::vector<Texel> _next_claimed;
   std::vector<Texel> _next_free;
};

struct Placement
{
   glm::ivec2 corner{0};  //!< the mask's lowest texel, padding included
   glm::ivec2 size{0};
   int orientation = 0;
};

/// every chart's mask in each of its turns at one scale
using ChartMasks = std::vector<std::array<Mask, orientation_count>>;

ChartMasks rasterMasks(
   const std::vector<Chart>& charts,
   const std::vector<std::array<Orientation, orientation_count>>& orientations,
   const std::vector<std::size_t>& packed,
   float scale,
   int padding
)
{
   ChartMasks masks(charts.size());
   parallelFor(
      packed.size() * orientation_count,
      [&](std::size_t i)
      {
         const auto c = packed[i / orientation_count];
         const auto q = i % orientation_count;
         masks[c][q] = rasterMask(charts[c], orientations[c][q], scale, padding);
      }
   );
   return masks;
}

/// places the charts' masks in order, each at the lowest free spot, then the leftmost, in the turn that ends lowest
std::optional<std::vector<Placement>> placeAll(const ChartMasks& masks, const std::vector<std::size_t>& order, const UvPackOptions& options)
{
   Occupancy occupancy(options.resolution);
   std::vector<Placement> placements(masks.size());
   for (const auto index : order)
   {
      // the turn whose top edge ends lowest keeps the packed charts low and even
      std::optional<Placement> best;
      for (int q = 0; q < orientation_count; ++q)
      {
         const auto& mask = masks[index][static_cast<std::size_t>(q)];
         const int best_top = best ? (best->corner.y + best->size.y) : (options.resolution + 1);
         for (int y = 0; (y + mask.height) < best_top; ++y)
         {
            if (const auto x = occupancy.fitInRow(mask, 0, y))
            {
               best = Placement{{*x, y}, {mask.width, mask.height}, q};
               break;
            }
         }
      }
      if (!best)
      {
         return std::nullopt;
      }
      occupancy.claim(masks[index][static_cast<std::size_t>(best->orientation)], best->corner.x, best->corner.y);
      placements[index] = *best;
   }
   return placements;
}

/// the placements of the first order whose charts all fit at this scale, or nothing
std::optional<std::vector<Placement>> placeInAnyOrder(
   const std::vector<Chart>& charts,
   const std::vector<std::array<Orientation, orientation_count>>& orientations,
   const std::vector<std::vector<std::size_t>>& orders,
   float scale,
   const UvPackOptions& options
)
{
   const auto masks = rasterMasks(charts, orientations, orders.front(), scale, options.padding);
   // each order packs into its own occupancy, so only as many run side by side as the memory budget holds; batches go
   // in order and stop at the first that fits, which keeps the answer the first order that fits
   const auto occupancy_bytes = static_cast<std::size_t>(options.resolution) * options.resolution * occupancy_bytes_per_texel;
   const auto threads = static_cast<std::size_t>(std::max(1u, std::thread::hardware_concurrency()));
   const auto batch = std::clamp<std::size_t>(occupancy_budget / std::max<std::size_t>(occupancy_bytes, 1), 1, threads);
   for (std::size_t begin = 0; begin < orders.size(); begin += batch)
   {
      const auto count = std::min(batch, orders.size() - begin);
      std::vector<std::optional<std::vector<Placement>>> placed(count);
      parallelFor(count, [&](std::size_t i) { placed[i] = placeAll(masks, orders[begin + i], options); });
      const auto first = std::ranges::find_if(placed, [](const auto& p) { return p.has_value(); });
      if (first != placed.end())
      {
         return std::move(*first);
      }
   }
   return std::nullopt;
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
   if (options.resolution > max_side)
   {
      return std::nullopt;
   }
   std::vector<Chart> charts(chart_count);
   for (std::uint32_t v = 0; v < vertex_chart.size(); ++v)
   {
      if (vertex_chart[v] != unpacked_chart)
      {
         charts[vertex_chart[v]].vertices.push_back(v);
      }
   }
   std::vector<std::uint32_t> local(uvs.size());
   for (const auto& chart : charts)
   {
      for (std::uint32_t i = 0; i < chart.vertices.size(); ++i)
      {
         local[chart.vertices[i]] = i;
      }
   }
   double chart_area = 0.0;
   for (std::size_t i = 0; (i + 2) < indices.size(); i += 3)
   {
      const auto c = vertex_chart[indices[i]];
      if (c == unpacked_chart)
      {
         continue;
      }
      for (std::size_t k = 0; k < 3; ++k)
      {
         charts[c].triangles.push_back(local[indices[i + k]]);
      }
      chart_area += 0.5 * std::abs(static_cast<double>(cross(uvs[indices[i]], uvs[indices[i + 1]], uvs[indices[i + 2]])));
   }
   std::vector<std::size_t> order;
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
      order.push_back(c);
   }
   UvPacking packing;
   packing.rects.resize(chart_count);
   if (order.empty())
   {
      return packing;
   }
   std::vector<std::array<Orientation, orientation_count>> orientations(charts.size());
   for (const auto c : order)
   {
      for (int q = 0; q < orientation_count; ++q)
      {
         orientations[c][static_cast<std::size_t>(q)] = oriented(charts[c], q);
      }
   }
   // largest first: the small ones fill the gaps the large ones leave
   std::ranges::stable_sort(
      order, [&](std::size_t a, std::size_t b) { return (charts[a].size.x * charts[a].size.y) > (charts[b].size.x * charts[b].size.y); }
   );

   // greedy placement depends on the order in a way nothing predicts: besides largest first, a few fixed shuffles are
   // tried at each scale, and the scale fits when any of them fits
   std::vector<std::vector<std::size_t>> orders{order};
   std::mt19937 generator(packing_seed);
   while ((orders.size() < order_count) && (order.size() > 1))
   {
      auto shuffled = order;
      for (std::size_t i = shuffled.size(); i > 1; --i)
      {
         std::swap(shuffled[i - 1], shuffled[generator() % i]);
      }
      orders.push_back(std::move(shuffled));
   }

   // the charts cannot cover more than the texture, which bounds the scale from above
   const auto side = static_cast<float>(options.resolution);
   float high = side / static_cast<float>(std::sqrt(std::max(chart_area, 1e-12)));
   // nor can any chart be wider than the texture: a flat chart (no area, but a length) would otherwise ask for masks
   // billions of texels wide
   for (const auto c : order)
   {
      const float extent = std::max(charts[c].size.x, charts[c].size.y);
      if (extent > 0.0f)
      {
         high = std::min(high, side / extent);
      }
   }
   float low = 0.0f;
   auto placements = placeInAnyOrder(charts, orientations, orders, high, options);
   if (placements)
   {
      low = high;
   }
   for (int step = 0; (step < scale_bisection_steps) && (low < high); ++step)
   {
      const float middle = 0.5f * (low + high);
      if (auto tried = placeInAnyOrder(charts, orientations, orders, middle, options))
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
      packing.rects[c] = UvPackedRect{placement.corner, placement.corner + placement.size};
      const glm::vec2 corner = glm::vec2(placement.corner + glm::ivec2(options.padding));
      for (std::size_t i = 0; i < chart.vertices.size(); ++i)
      {
         uvs[chart.vertices[i]] = (corner + orientations[c][static_cast<std::size_t>(placement.orientation)].points[i] * low) / side;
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
