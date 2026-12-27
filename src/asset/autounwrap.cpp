#include "asset/autounwrap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>
#include <numeric>
#include <optional>
#include <unordered_map>

#include "asset/uvrelax.h"

namespace
{
constexpr int relax_iterations = 30;
// a piece of a part smaller than this share of the mesh joins the chart around it
constexpr double min_piece_share = 0.002;
constexpr std::size_t min_piece_triangles = 4;
constexpr int piece_rounds = 4;
constexpr int smoothing_passes = 2;
constexpr int seam_candidates = 36;
constexpr float seam_band = 1.0f / seam_candidates;
// a turned seam must be this much less visible than the shape's own, so seams only move for a clear gain
constexpr float seam_gain = 0.85f;
// how much a surface facing the camera (-Y), the top (+Z) and an open surface count against a seam there
constexpr float front_weight = 1.0f;
constexpr float top_weight = 0.5f;
constexpr float min_visibility = 0.05f;
constexpr int fill_passes = 200;
constexpr float worst_share = 0.95f;
// twins must lie this close to each other's mirror image, as a share of their size, and match in area this well
constexpr float mirror_distance_share = 0.1f;
constexpr double mirror_area_share = 0.1;
constexpr float min_scale = 1e-6f;
// a part pinches in where its rows are this much shorter than the widest rows on both sides; it splits there, as a
// crocheted head is made apart from the body
constexpr float pinch_share = 0.75f;
constexpr int pinch_bins = 40;
// near a pole the rows shrink to nothing and one seam cannot let the surface lie flat: relief cuts across the part's
// sides open the caps where rows are shorter than this share of the part's longest row
constexpr float relief_ring_share = 0.8f;
// the relief cuts start about a quarter turn either side of the seam and move up to relief_freedom turns to where they
// are seen least
constexpr std::array<float, 2> relief_turns{0.25f, 0.75f};
constexpr float relief_freedom = 0.0625f;
// an end of a chart only has a cap where its rows shrink below this share of its longest row: a pole, not an open end
constexpr float pole_ring_share = 0.5f;
// a cap smaller than this share of its chart is a sliver at an open end, not worth a cut
constexpr double min_cap_share = 0.05;
// a cap reaches at most this share of its chart's length from its pole
constexpr float max_cap_share = 0.45f;
// a cap facing the camera this much (area weighted mean of -normal.y) gets no relief cuts: they would show from the front
constexpr float front_cap_facing = 0.25f;

struct ChartKey
{
   int object = -1;
   int part = -1;    //!< >= 0: the shape's part; below: -1 - the facing direction (0..5: +x, -x, +y, -y, +z, -z)
   int segment = 0;  //!< 1 beyond the narrowest ring of a part that pinches in (the head beyond the neck)
   bool operator==(const ChartKey&) const = default;
};

struct Corner
{
   bool valid = false;
   float around = 0.0f;  //!< unwrapped next to the triangle's centre, seam turn applied
   float along = 0.0f;
   float ring = 0.0f;
};

int find(std::vector<int>& parent, int i)
{
   while (parent[static_cast<std::size_t>(i)] != i)
   {
      parent[static_cast<std::size_t>(i)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(i)])];
      i = parent[static_cast<std::size_t>(i)];
   }
   return i;
}

void unite(std::vector<int>& parent, int a, int b)
{
   parent[static_cast<std::size_t>(find(parent, a))] = find(parent, b);
}

std::uint64_t edgeKey(std::uint32_t a, std::uint32_t b)
{
   return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

float circularDistance(float a, float b)
{
   const float d = std::abs(a - b) - std::floor(std::abs(a - b));
   return std::min(d, 1.0f - d);
}

float fract(float x)
{
   return x - std::floor(x);
}

int facing(const glm::vec3& n)
{
   const glm::vec3 a = glm::abs(n);
   const int axis = (a.x >= a.y && a.x >= a.z) ? 0 : ((a.y >= a.z) ? 1 : 2);
   return 2 * axis + ((n[axis] < 0.0f) ? 1 : 0);
}

/// how much a seam at a surface point would be seen: most on the front, less on top, least on the back, underneath
/// and where the surface is hidden
float visibility(const SurfaceCoordinateSample& s)
{
   return s.occlusion * std::max(min_visibility, 1.0f - front_weight * s.normal.y + top_weight * s.normal.z);
}

struct Mesher
{
   const Mesh& mesh;
   std::size_t triangle_count = 0;
   std::vector<glm::vec3> normals;
   std::vector<double> areas;
   std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edge_triangles;

   explicit Mesher(const Mesh& m) : mesh(m), triangle_count(m.indices.size() / 3)
   {
      for (std::uint32_t t = 0; t < triangle_count; ++t)
      {
         const auto& a = mesh.positions[mesh.indices[3 * t]];
         const glm::vec3 n = glm::cross(mesh.positions[mesh.indices[3 * t + 1]] - a, mesh.positions[mesh.indices[3 * t + 2]] - a);
         areas.push_back(0.5 * glm::length(n));
         normals.push_back(glm::length(n) > 0.0f ? glm::normalize(n) : glm::vec3(0.0f, 0.0f, 1.0f));
         for (int i = 0; i < 3; ++i)
         {
            edge_triangles[edgeKey(mesh.indices[3 * t + i], mesh.indices[3 * t + (i + 1) % 3])].push_back(t);
         }
      }
   }

   std::uint32_t vertex(std::uint32_t t, int i) const
   {
      return mesh.indices[3 * t + static_cast<std::uint32_t>(i)];
   }

   int slotOf(std::uint32_t t, std::uint32_t v) const
   {
      for (int i = 0; i < 3; ++i)
      {
         if (vertex(t, i) == v)
         {
            return i;
         }
      }
      return -1;
   }

   template <typename Visit>
   void forNeighbours(std::uint32_t t, Visit visit) const
   {
      for (int i = 0; i < 3; ++i)
      {
         const std::uint32_t a = vertex(t, i);
         const std::uint32_t b = vertex(t, (i + 1) % 3);
         for (const auto other : edge_triangles.at(edgeKey(a, b)))
         {
            if (other != t)
            {
               visit(other, a, b);
            }
         }
      }
   }
};

/// splits each part where it pinches in most (the neck between body and head): the triangles beyond get segment 1
void splitAtPinches(const Mesher& m, const AutoUnwrapSurface& surface, std::vector<ChartKey>& keys)
{
   std::map<std::pair<int, int>, std::vector<std::uint32_t>> parts;
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      if (keys[t].part >= 0)
      {
         parts[{keys[t].object, keys[t].part}].push_back(t);
      }
   }
   for (const auto& [part, triangles] : parts)
   {
      const float length = std::max(surface.centres[triangles.front()].part_length, min_scale);
      std::array<float, pinch_bins> ring{};
      for (const auto t : triangles)
      {
         const auto& s = surface.centres[t];
         if ((s.object_id != part.first) || (s.part != part.second))
         {
            continue;  // a border triangle whose centre lies on the neighbouring part
         }
         const int bin = std::clamp(static_cast<int>(s.along / length * pinch_bins), 0, pinch_bins - 1);
         ring[static_cast<std::size_t>(bin)] = std::max(ring[static_cast<std::size_t>(bin)], s.ring);
      }
      int pinch = -1;
      float deepest = pinch_share;
      for (int i = 1; (i + 1) < pinch_bins; ++i)
      {
         const float before = *std::max_element(ring.begin(), ring.begin() + i);
         const float after = *std::max_element(ring.begin() + i + 1, ring.end());
         const float here = ring[static_cast<std::size_t>(i)];
         const float share = here / std::max(std::min(before, after), min_scale);
         if ((here > 0.0f) && (share < deepest))
         {
            deepest = share;
            pinch = i;
         }
      }
      if (pinch < 0)
      {
         continue;
      }
      const float split = (static_cast<float>(pinch) + 0.5f) * length / pinch_bins;
      for (const auto t : triangles)
      {
         keys[t].segment = (surface.centres[t].along > split) ? 1 : 0;
      }
   }
}

ChartKey sampleKey(const SurfaceCoordinateSample& s, const glm::vec3& normal)
{
   return (s.part >= 0) ? ChartKey{s.object_id, s.part} : ChartKey{s.object_id, -1 - facing(normal)};
}

/// the chart each triangle starts in: the one most of its corners lie in (its centre's when they all differ), so
/// borders run along the parts' outlines instead of zig-zagging with the triangles' centres; lone triangles are taken
/// by their neighbours
std::vector<ChartKey> triangleKeys(const Mesher& m, const AutoUnwrapSurface& surface)
{
   std::vector<ChartKey> keys(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      std::array<ChartKey, 3> corner_keys{};
      for (std::size_t i = 0; i < 3; ++i)
      {
         corner_keys[i] = sampleKey(surface.corners[3 * t + i], m.normals[t]);
      }
      keys[t] = sampleKey(surface.centres[t], m.normals[t]);
      for (const auto& key : corner_keys)
      {
         if (std::ranges::count(corner_keys, key) >= 2)
         {
            keys[t] = key;
         }
      }
   }
   for (int pass = 0; pass < smoothing_passes; ++pass)
   {
      auto next = keys;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         std::vector<ChartKey> around;
         m.forNeighbours(t, [&](std::uint32_t other, std::uint32_t, std::uint32_t) { around.push_back(keys[other]); });
         for (const auto& key : around)
         {
            if (!(key == keys[t]) && (std::ranges::count(around, key) >= 2))
            {
               next[t] = key;
            }
         }
      }
      keys = std::move(next);
   }
   splitAtPinches(m, surface, keys);
   return keys;
}

/// splits the triangles into connected charts of one key each; pieces too small to stand alone join a neighbour
std::vector<int> connectedCharts(const Mesher& m, std::vector<ChartKey>& keys, int& chart_count)
{
   const double total = std::accumulate(m.areas.begin(), m.areas.end(), 0.0);
   std::vector<int> chart(m.triangle_count);
   for (int round = 0; round < 4; ++round)
   {
      std::vector<int> parent(m.triangle_count);
      std::iota(parent.begin(), parent.end(), 0);
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t, std::uint32_t)
            {
               if (keys[other] == keys[t])
               {
                  unite(parent, static_cast<int>(t), static_cast<int>(other));
               }
            }
         );
      }
      std::unordered_map<int, double> piece_area;
      std::unordered_map<int, std::size_t> piece_size;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         const int root = find(parent, static_cast<int>(t));
         piece_area[root] += m.areas[t];
         ++piece_size[root];
      }
      bool merged = false;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         const int root = find(parent, static_cast<int>(t));
         if ((piece_area[root] >= min_piece_share * total) && (piece_size[root] >= min_piece_triangles))
         {
            continue;
         }
         // join the neighbouring piece with the largest area
         double best = -1.0;
         ChartKey best_key = keys[t];
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t, std::uint32_t)
            {
               const int other_root = find(parent, static_cast<int>(other));
               if ((other_root != root) && (piece_area[other_root] > best))
               {
                  best = piece_area[other_root];
                  best_key = keys[other];
               }
            }
         );
         merged = merged || !(best_key == keys[t]);
         keys[t] = best_key;
      }
      std::unordered_map<int, int> numbers;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         chart[t] = numbers.try_emplace(find(parent, static_cast<int>(t)), static_cast<int>(numbers.size())).first->second;
      }
      chart_count = static_cast<int>(numbers.size());
      if (!merged)
      {
         break;
      }
   }
   return chart;
}

/// the charts after the cuts, which can leave a chart in several pieces
struct ChartLayout
{
   std::vector<int> chart;            //!< per triangle
   std::vector<ChartKey> keys;        //!< per triangle
   std::vector<ChartKey> chart_keys;  //!< per chart
   std::vector<float> turns;          //!< per chart: its seam's turn
};

/// true when two neighbouring triangles share both corners of their edge, so their texture coordinates run on
bool welded(const Mesher& m, std::vector<int>& corner_parent, std::uint32_t t1, std::uint32_t t2, std::uint64_t edge)
{
   for (const auto v : {static_cast<std::uint32_t>(edge >> 32), static_cast<std::uint32_t>(edge & 0xffffffffu)})
   {
      if (find(corner_parent, static_cast<int>(3 * t1 + m.slotOf(t1, v))) !=
          find(corner_parent, static_cast<int>(3 * t2 + m.slotOf(t2, v))))
      {
         return false;
      }
   }
   return true;
}

void weld(const Mesher& m, std::vector<int>& corner_parent, std::uint32_t t1, std::uint32_t t2, std::uint64_t edge)
{
   for (const auto v : {static_cast<std::uint32_t>(edge >> 32), static_cast<std::uint32_t>(edge & 0xffffffffu)})
   {
      unite(corner_parent, static_cast<int>(3 * t1 + m.slotOf(t1, v)), static_cast<int>(3 * t2 + m.slotOf(t2, v)));
   }
}

/// the piece of its chart each triangle lies in: triangles joined by welded edges
std::vector<int> pieces(const Mesher& m, const ChartLayout& layout, std::vector<int>& corner_parent)
{
   std::vector<int> parent(m.triangle_count);
   std::iota(parent.begin(), parent.end(), 0);
   for (const auto& [edge, triangles] : m.edge_triangles)
   {
      if ((triangles.size() == 2) && (layout.chart[triangles[0]] == layout.chart[triangles[1]]) &&
          welded(m, corner_parent, triangles[0], triangles[1], edge))
      {
         unite(parent, static_cast<int>(triangles[0]), static_cast<int>(triangles[1]));
      }
   }
   std::vector<int> piece(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      piece[t] = find(parent, static_cast<int>(t));
   }
   return piece;
}

/// a piece too small to stand alone joins the piece next to it with the largest area, across the edges they share (the
/// nearest triangle's piece when it shares none); a triangle that changes chart loses its coordinates and takes its
/// neighbours'. Returns whether a piece moved.
bool mergeSmallPieces(const Mesher& m, ChartLayout& layout, std::vector<int>& corner_parent, std::vector<Corner>& corners)
{
   const auto piece = pieces(m, layout, corner_parent);
   const double total = std::accumulate(m.areas.begin(), m.areas.end(), 0.0);
   std::unordered_map<int, double> area;
   std::unordered_map<int, std::size_t> size;
   std::unordered_map<int, std::vector<std::uint32_t>> members;
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      area[piece[t]] += m.areas[t];
      ++size[piece[t]];
      members[piece[t]].push_back(t);
   }
   const auto is_small = [&](int p) { return (area[p] < min_piece_share * total) || (size[p] < min_piece_triangles); };
   const auto centre = [&](std::uint32_t t)
   { return (m.mesh.positions[m.vertex(t, 0)] + m.mesh.positions[m.vertex(t, 1)] + m.mesh.positions[m.vertex(t, 2)]) / 3.0f; };
   bool moved = false;
   for (const auto& [p, triangles] : members)
   {
      if (!is_small(p))
      {
         continue;
      }
      int target = -1;
      for (const auto t : triangles)
      {
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t, std::uint32_t)
            {
               if ((piece[other] != p) && ((target < 0) || (area[piece[other]] > area[target])))
               {
                  target = piece[other];
               }
            }
         );
      }
      if (target < 0)
      {
         float nearest = std::numeric_limits<float>::max();
         for (std::uint32_t t = 0; t < m.triangle_count; ++t)
         {
            const float distance = glm::length(centre(t) - centre(triangles.front()));
            if ((piece[t] != p) && !is_small(piece[t]) && (distance < nearest))
            {
               nearest = distance;
               target = piece[t];
            }
         }
      }
      if (target < 0)
      {
         continue;
      }
      const int target_chart = layout.chart[members[target].front()];
      for (const auto t : triangles)
      {
         if (layout.chart[t] != target_chart)
         {
            layout.chart[t] = target_chart;
            layout.keys[t] = layout.chart_keys[static_cast<std::size_t>(target_chart)];
            for (std::size_t i = 0; i < 3; ++i)
            {
               corners[3 * t + i].valid = false;
            }
         }
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t a, std::uint32_t b)
            {
               if (piece[other] == target)
               {
                  weld(m, corner_parent, t, other, edgeKey(a, b));
               }
            }
         );
      }
      moved = true;
   }
   return moved;
}

/// every piece of a chart that stays apart from the rest becomes a chart of its own; charts left empty are dropped
void separatePieces(const Mesher& m, ChartLayout& layout, std::vector<int>& corner_parent)
{
   const auto piece = pieces(m, layout, corner_parent);
   std::map<int, int> number_of_piece;
   ChartLayout separated{layout.chart, layout.keys, {}, {}};
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      const auto [it, added] = number_of_piece.try_emplace(piece[t], static_cast<int>(separated.chart_keys.size()));
      if (added)
      {
         separated.chart_keys.push_back(layout.chart_keys[static_cast<std::size_t>(layout.chart[t])]);
         separated.turns.push_back(layout.turns[static_cast<std::size_t>(layout.chart[t])]);
      }
      separated.chart[t] = it->second;
   }
   layout = std::move(separated);
}

/// the turn of a part's seam (share of a full turn) where it is least seen; 0 keeps the shape's own seam
float leastVisibleSeamTurn(const std::vector<std::uint32_t>& triangles, const Mesher& m, const AutoUnwrapSurface& surface)
{
   std::array<double, seam_candidates> seen{};
   std::array<double, seam_candidates> weight{};
   for (const auto t : triangles)
   {
      const auto& s = surface.centres[t];
      for (int k = 0; k < seam_candidates; ++k)
      {
         if (circularDistance(s.around, static_cast<float>(k) / seam_candidates) < seam_band)
         {
            seen[static_cast<std::size_t>(k)] += m.areas[t] * visibility(s);
            weight[static_cast<std::size_t>(k)] += m.areas[t];
         }
      }
   }
   const auto cost = [&](int k) { return (weight[k] > 0.0) ? (seen[k] / weight[k]) : 1e9; };
   int best = 0;
   for (int k = 1; k < seam_candidates; ++k)
   {
      best = (cost(k) < cost(best)) ? k : best;
   }
   return (cost(best) < seam_gain * cost(0)) ? (static_cast<float>(best) / seam_candidates) : 0.0f;
}

bool liesOn(const SurfaceCoordinateSample& s, const ChartKey& key)
{
   return (s.object_id == key.object) && (s.part == key.part);
}

/// the sample a triangle's corners are unwrapped next to: its centre, or a corner when only the corners lie on its part
std::optional<const SurfaceCoordinateSample*> referenceSample(const AutoUnwrapSurface& surface, std::uint32_t t, const ChartKey& key)
{
   if (liesOn(surface.centres[t], key))
   {
      return &surface.centres[t];
   }
   for (std::size_t i = 0; i < 3; ++i)
   {
      if (liesOn(surface.corners[3 * t + i], key))
      {
         return &surface.corners[3 * t + i];
      }
   }
   return std::nullopt;
}

/// a corner's coordinates for its triangle's chart, unwrapped next to the triangle's reference sample
Corner cornerOf(const SurfaceCoordinateSample& centre, const SurfaceCoordinateSample& corner, const ChartKey& key, float turn)
{
   Corner c;
   if (!liesOn(corner, key))
   {
      return c;
   }
   const float reference = fract(centre.around - turn);
   c.around = fract(corner.around - turn);
   c.around += std::round(reference - c.around);
   c.along = corner.along;
   c.ring = corner.ring;
   c.valid = std::abs(corner.along - centre.along) < 0.5f * std::max(corner.part_length, min_scale);
   return c;
}

/// the ends of a chart where its rows shrink towards a pole, and the relief cuts that open them
struct Cap
{
   float ring = 0.0f;                                 //!< rows shorter than this belong to a cap
   float start = std::numeric_limits<float>::max();   //!< along before which the start cap lies
   float end = std::numeric_limits<float>::lowest();  //!< along after which the end cap lies
   std::array<std::vector<float>, 2> cuts;            //!< the relief cuts' turns (after the seam's) in the start and end cap
};

/// 0 in the start cap, 1 in the end cap, -1 outside both
int capEnd(const Cap& cap, const SurfaceCoordinateSample& s)
{
   if (s.ring >= cap.ring)
   {
      return -1;
   }
   return (s.along < cap.start) ? 0 : ((s.along > cap.end) ? 1 : -1);
}

/// true between two neighbouring triangles of a cap that lie on either side of a relief cut
bool reliefCut(const Cap& cap, const SurfaceCoordinateSample& a, const SurfaceCoordinateSample& b, float turn)
{
   const int end = capEnd(cap, a);
   if ((end < 0) || (capEnd(cap, b) != end))
   {
      return false;
   }
   const float around_a = fract(a.around - turn);
   const float around_b = fract(b.around - turn);
   return std::ranges::any_of(
      cap.cuts[static_cast<std::size_t>(end)],
      [&](float cut) { return (std::abs(around_a - around_b) < relief_turns[0]) && ((around_a < cut) != (around_b < cut)); }
   );
}

/// each cap's relief cuts, where they are seen least; none at an open end (no pole) or in a cap facing the front
void chooseReliefCuts(
   const std::vector<std::uint32_t>& triangles,
   const Mesher& m,
   const AutoUnwrapSurface& surface,
   const ChartKey& key,
   float turn,
   Cap& cap
)
{
   double chart_area = 0.0;
   for (const auto t : triangles)
   {
      chart_area += m.areas[t];
   }
   for (int end = 0; end < 2; ++end)
   {
      float shortest_row = std::numeric_limits<float>::max();
      double area = 0.0;
      double facing_front = 0.0;
      std::array<double, seam_candidates> seen{};
      std::array<double, seam_candidates> weight{};
      for (const auto t : triangles)
      {
         const auto& s = surface.centres[t];
         if (!liesOn(s, key) || (capEnd(cap, s) != end))
         {
            continue;
         }
         shortest_row = std::min(shortest_row, s.ring);
         area += m.areas[t];
         facing_front -= m.areas[t] * s.normal.y;
         for (int k = 0; k < seam_candidates; ++k)
         {
            if (circularDistance(fract(s.around - turn), static_cast<float>(k) / seam_candidates) < seam_band)
            {
               seen[static_cast<std::size_t>(k)] += m.areas[t] * visibility(s);
               weight[static_cast<std::size_t>(k)] += m.areas[t];
            }
         }
      }
      const bool has_pole = (area > (min_cap_share * chart_area)) && (shortest_row < (pole_ring_share * cap.ring / relief_ring_share));
      if (!has_pole || (facing_front > (front_cap_facing * area)))
      {
         continue;
      }
      for (const float centre : relief_turns)
      {
         int best = -1;
         double best_cost = std::numeric_limits<double>::max();
         for (int k = 0; k < seam_candidates; ++k)
         {
            const float candidate = static_cast<float>(k) / seam_candidates;
            const double cost = (weight[static_cast<std::size_t>(k)] > 0.0)
                                   ? (seen[static_cast<std::size_t>(k)] / weight[static_cast<std::size_t>(k)])
                                   : best_cost;
            if ((std::abs(candidate - centre) <= relief_freedom) && (cost < best_cost))
            {
               best_cost = cost;
               best = k;
            }
         }
         cap.cuts[static_cast<std::size_t>(end)].push_back((best >= 0) ? (static_cast<float>(best) / seam_candidates) : centre);
      }
   }
}

glm::vec2 projected(const glm::vec3& p, int direction)
{
   switch (direction / 2)
   {
      case 0:
         return {p.y, p.z};
      case 1:
         return {p.x, p.z};
      default:
         return {p.x, p.y};
   }
}

double signedArea(const glm::vec2& a, const glm::vec2& b, const glm::vec2& c)
{
   return 0.5 * (static_cast<double>(b.x - a.x) * (c.y - a.y) - static_cast<double>(b.y - a.y) * (c.x - a.x));
}

/// the singular values of the map from a triangle's surface to its texture coordinates, both in millimetres
glm::vec2
scaleChanges(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec2& ua, const glm::vec2& ub, const glm::vec2& uc)
{
   const glm::vec3 e1 = b - a;
   const glm::vec3 e2 = c - a;
   const float length = glm::length(e1);
   const float height = glm::length(glm::cross(e1, e2)) / std::max(length, min_scale);
   if ((length <= min_scale) || (height <= min_scale))
   {
      return glm::vec2(1.0f);
   }
   const glm::vec2 x1(length, 0.0f);
   const glm::vec2 x2(glm::dot(e2, e1) / length, height);
   const glm::vec2 d1 = ub - ua;
   const glm::vec2 d2 = uc - ua;
   // J = [d1 d2] * inverse([x1 x2])
   const float det = x1.x * x2.y - x2.x * x1.y;
   const float i00 = x2.y / det, i01 = -x2.x / det, i10 = -x1.y / det, i11 = x1.x / det;
   const float j00 = d1.x * i00 + d2.x * i10, j01 = d1.x * i01 + d2.x * i11;
   const float j10 = d1.y * i00 + d2.y * i10, j11 = d1.y * i01 + d2.y * i11;
   const float e = 0.5f * (j00 + j11), f = 0.5f * (j00 - j11), g = 0.5f * (j10 + j01), h = 0.5f * (j10 - j01);
   const float q = std::sqrt(e * e + h * h), r = std::sqrt(f * f + g * g);
   return {q + r, std::abs(q - r)};
}

/// the closest point to p on triangle abc, as barycentric weights (Ericson, Real-Time Collision Detection 5.1.5)
glm::vec3 closestBarycentric(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
{
   const glm::vec3 ab = b - a, ac = c - a, ap = p - a;
   const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
   if ((d1 <= 0.0f) && (d2 <= 0.0f))
   {
      return {1, 0, 0};
   }
   const glm::vec3 bp = p - b;
   const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
   if ((d3 >= 0.0f) && (d4 <= d3))
   {
      return {0, 1, 0};
   }
   const float vc = d1 * d4 - d3 * d2;
   if ((vc <= 0.0f) && (d1 >= 0.0f) && (d3 <= 0.0f))
   {
      const float v = d1 / (d1 - d3);
      return {1 - v, v, 0};
   }
   const glm::vec3 cp = p - c;
   const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
   if ((d6 >= 0.0f) && (d5 <= d6))
   {
      return {0, 0, 1};
   }
   const float vb = d5 * d2 - d1 * d6;
   if ((vb <= 0.0f) && (d2 >= 0.0f) && (d6 <= 0.0f))
   {
      const float w = d2 / (d2 - d6);
      return {1 - w, 0, w};
   }
   const float va = d3 * d6 - d5 * d4;
   if ((va <= 0.0f) && ((d4 - d3) >= 0.0f) && ((d5 - d6) >= 0.0f))
   {
      const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
      return {0, 1 - w, w};
   }
   const float denominator = 1.0f / (va + vb + vc);
   const float v = vb * denominator, w = vc * denominator;
   return {1 - v - w, v, w};
}

/// where a vertex of a mirrored twin reads its coordinates: a triangle of the original and the weights in it
struct MirrorSource
{
   std::uint32_t vertex = 0;
   std::uint32_t triangle = 0;
   glm::vec3 weights{0.0f};
};

struct ChartGeometry
{
   std::vector<std::uint32_t> triangles;  //!< output triangle numbers
   glm::vec3 centre{0.0f};
   double area = 0.0;
};
}  // namespace

std::vector<glm::vec3> autoUnwrapSamplePoints(const Mesh& mesh)
{
   const std::size_t count = mesh.indices.size() / 3;
   std::vector<glm::vec3> points(4 * count);
   for (std::size_t t = 0; t < count; ++t)
   {
      const auto& a = mesh.positions[mesh.indices[3 * t]];
      const auto& b = mesh.positions[mesh.indices[3 * t + 1]];
      const auto& c = mesh.positions[mesh.indices[3 * t + 2]];
      const glm::vec3 centre = (a + b + c) / 3.0f;
      points[t] = centre;
      points[count + 3 * t] = glm::mix(a, centre, auto_unwrap_corner_inset);
      points[count + 3 * t + 1] = glm::mix(b, centre, auto_unwrap_corner_inset);
      points[count + 3 * t + 2] = glm::mix(c, centre, auto_unwrap_corner_inset);
   }
   return points;
}

std::expected<AutoUnwrapResult, std::string>
autoUnwrap(const Mesh& mesh, const AutoUnwrapSurface& surface, const AutoUnwrapOptions& options)
{
   const Mesher m(mesh);
   if (m.triangle_count == 0)
   {
      return std::unexpected("the mesh has no triangles");
   }
   if ((surface.centres.size() != m.triangle_count) || (surface.corners.size() != 3 * m.triangle_count))
   {
      return std::unexpected("Auto Unwrap needs one surface sample per triangle and three per corner");
   }
   auto keys = triangleKeys(m, surface);
   int chart_count = 0;
   auto chart = connectedCharts(m, keys, chart_count);
   std::vector<ChartKey> chart_keys(static_cast<std::size_t>(chart_count));
   std::vector<std::vector<std::uint32_t>> chart_triangles(static_cast<std::size_t>(chart_count));
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      chart_keys[static_cast<std::size_t>(chart[t])] = keys[t];
      chart_triangles[static_cast<std::size_t>(chart[t])].push_back(t);
   }

   // each part's seam: where the shape puts it, or turned round the part to where it is seen least
   std::vector<float> turns(static_cast<std::size_t>(chart_count), 0.0f);
   for (std::size_t c = 0; c < turns.size(); ++c)
   {
      if ((chart_keys[c].part >= 0) && !surface.hand_placed_seams.contains(chart_keys[c].object))
      {
         turns[c] = leastVisibleSeamTurn(chart_triangles[c], m, surface);
      }
   }

   // every corner's coordinates in its triangle's chart; a triangle taken from another part has none of its own
   std::vector<Corner> corners(3 * m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      const auto& key = keys[t];
      const auto reference = referenceSample(surface, t, key);
      if ((key.part < 0) || !reference)
      {
         continue;
      }
      for (int i = 0; i < 3; ++i)
      {
         corners[3 * t + i] = cornerOf(**reference, surface.corners[3 * t + i], key, turns[static_cast<std::size_t>(chart[t])]);
      }
   }

   // a chart's caps, from each pole to the first row that is long enough, get relief cuts
   std::vector<Cap> caps(static_cast<std::size_t>(chart_count));
   std::vector<std::pair<float, float>> along_range(caps.size(), {std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest()});
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      if ((keys[t].part >= 0) && liesOn(surface.centres[t], keys[t]))
      {
         auto& cap = caps[static_cast<std::size_t>(chart[t])];
         cap.ring = std::max(cap.ring, relief_ring_share * surface.centres[t].ring);
         auto& [first, last] = along_range[static_cast<std::size_t>(chart[t])];
         first = std::min(first, surface.centres[t].along);
         last = std::max(last, surface.centres[t].along);
      }
   }
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      auto& cap = caps[static_cast<std::size_t>(chart[t])];
      if ((keys[t].part >= 0) && (surface.centres[t].ring >= cap.ring))
      {
         cap.start = std::min(cap.start, surface.centres[t].along);
         cap.end = std::max(cap.end, surface.centres[t].along);
      }
   }
   for (std::size_t c = 0; c < caps.size(); ++c)
   {
      // a cap that reached the far end of its chart would cut a piece off
      const auto [first, last] = along_range[c];
      caps[c].start = std::min(caps[c].start, first + max_cap_share * (last - first));
      caps[c].end = std::max(caps[c].end, last - max_cap_share * (last - first));
      if (chart_keys[c].part >= 0)
      {
         chooseReliefCuts(chart_triangles[c], m, surface, chart_keys[c], turns[c], caps[c]);
      }
   }

   // corners of one vertex stay together across edges where the coordinates run on; they part at the seam
   std::vector<int> parent(3 * m.triangle_count);
   std::iota(parent.begin(), parent.end(), 0);
   for (const auto& [edge, triangles] : m.edge_triangles)
   {
      if ((triangles.size() != 2) || (chart[triangles[0]] != chart[triangles[1]]))
      {
         continue;
      }
      const auto t1 = triangles[0];
      const auto t2 = triangles[1];
      const std::array<std::uint32_t, 2> ends{static_cast<std::uint32_t>(edge >> 32), static_cast<std::uint32_t>(edge & 0xffffffffu)};
      const float part_length = std::max(surface.centres[t1].part_length, min_scale);
      bool seam = false;
      for (const auto v : ends)
      {
         const auto& a = corners[3 * t1 + m.slotOf(t1, v)];
         const auto& b = corners[3 * t2 + m.slotOf(t2, v)];
         seam =
            seam || (a.valid && b.valid && ((std::abs(a.around - b.around) > 0.5f) || (std::abs(a.along - b.along) > 0.5f * part_length)));
      }
      seam =
         seam ||
         reliefCut(
            caps[static_cast<std::size_t>(chart[t1])], surface.centres[t1], surface.centres[t2], turns[static_cast<std::size_t>(chart[t1])]
         );
      if (!seam)
      {
         for (const auto v : ends)
         {
            unite(parent, static_cast<int>(3 * t1 + m.slotOf(t1, v)), static_cast<int>(3 * t2 + m.slotOf(t2, v)));
         }
      }
   }

   // pieces the cuts cut off join their neighbours or become charts of their own
   ChartLayout layout{std::move(chart), std::move(keys), std::move(chart_keys), std::move(turns)};
   for (int round = 0; (round < piece_rounds) && mergeSmallPieces(m, layout, parent, corners); ++round)
   {
   }
   separatePieces(m, layout, parent);
   chart = std::move(layout.chart);
   keys = std::move(layout.keys);
   chart_keys = std::move(layout.chart_keys);
   turns = std::move(layout.turns);
   chart_count = static_cast<int>(chart_keys.size());

   AutoUnwrapResult result;
   auto& out = result.mesh;
   out.chart_count = static_cast<std::uint32_t>(chart_count);
   out.indices.resize(mesh.indices.size());
   out.chart.assign(chart.begin(), chart.end());
   std::vector<std::uint32_t> vertex_chart;
   std::unordered_map<int, std::uint32_t> vertex_of_root;
   std::vector<glm::vec2> sums;
   std::vector<int> valid_count;
   for (std::uint32_t corner = 0; corner < 3 * m.triangle_count; ++corner)
   {
      const auto t = corner / 3;
      const auto [it, added] =
         vertex_of_root.try_emplace(find(parent, static_cast<int>(corner)), static_cast<std::uint32_t>(out.positions.size()));
      const auto v = it->second;
      if (added)
      {
         const auto source = mesh.indices[corner];
         out.positions.push_back(mesh.positions[source]);
         out.source_index.push_back(source);
         vertex_chart.push_back(static_cast<std::uint32_t>(chart[t]));
         sums.emplace_back(0.0f);
         valid_count.push_back(0);
      }
      out.indices[corner] = v;
      const auto& key = keys[t];
      if (key.part < 0)
      {
         sums[v] += projected(mesh.positions[mesh.indices[corner]], -1 - key.part);
         ++valid_count[v];
      }
      else if (corners[corner].valid)
      {
         sums[v] += glm::vec2((corners[corner].around - 0.5f) * corners[corner].ring, corners[corner].along);
         ++valid_count[v];
      }
   }
   out.uvs.resize(out.positions.size());
   std::vector<bool> known(out.positions.size());
   for (std::size_t v = 0; v < out.uvs.size(); ++v)
   {
      known[v] = valid_count[v] > 0;
      out.uvs[v] = known[v] ? sums[v] / static_cast<float>(valid_count[v]) : glm::vec2(0.0f);
   }
   // corners without coordinates of their own (where parts meet) take the mean of their neighbours
   std::vector<std::vector<std::uint32_t>> neighbours(out.positions.size());
   for (std::size_t i = 0; i < out.indices.size(); ++i)
   {
      neighbours[out.indices[i]].push_back(out.indices[(i / 3) * 3 + (i + 1) % 3]);
      neighbours[out.indices[i]].push_back(out.indices[(i / 3) * 3 + (i + 2) % 3]);
   }
   std::vector<bool> filled = known;
   for (int pass = 0; pass < fill_passes; ++pass)
   {
      for (std::size_t v = 0; v < out.uvs.size(); ++v)
      {
         if (known[v])
         {
            continue;
         }
         glm::vec2 sum(0.0f);
         int count = 0;
         for (const auto n : neighbours[v])
         {
            if (filled[n])
            {
               sum += out.uvs[n];
               ++count;
            }
         }
         if (count > 0)
         {
            out.uvs[v] = sum / static_cast<float>(count);
            filled[v] = true;
         }
      }
   }

   // relax each chart, the right way round
   std::vector<ChartGeometry> geometry(static_cast<std::size_t>(chart_count));
   std::vector<std::vector<std::uint32_t>> chart_vertices(static_cast<std::size_t>(chart_count));
   for (std::uint32_t v = 0; v < vertex_chart.size(); ++v)
   {
      chart_vertices[vertex_chart[v]].push_back(v);
   }
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      auto& g = geometry[static_cast<std::size_t>(chart[t])];
      g.triangles.push_back(t);
      g.area += m.areas[t];
      g.centre += static_cast<float>(m.areas[t]) *
                  (out.positions[out.indices[3 * t]] + out.positions[out.indices[3 * t + 1]] + out.positions[out.indices[3 * t + 2]]) /
                  3.0f;
   }
   std::vector<std::uint32_t> local(out.positions.size());
   for (std::size_t c = 0; c < geometry.size(); ++c)
   {
      auto& g = geometry[c];
      g.centre /= static_cast<float>(std::max(g.area, 1e-12));
      std::vector<glm::vec3> positions;
      std::vector<glm::vec2> uvs;
      for (const auto v : chart_vertices[c])
      {
         local[v] = static_cast<std::uint32_t>(positions.size());
         positions.push_back(out.positions[v]);
         uvs.push_back(out.uvs[v]);
      }
      std::vector<std::uint32_t> triangles;
      double area = 0.0;
      for (const auto t : g.triangles)
      {
         for (int i = 0; i < 3; ++i)
         {
            triangles.push_back(local[out.indices[3 * t + i]]);
         }
         area += signedArea(uvs[triangles[triangles.size() - 3]], uvs[triangles[triangles.size() - 2]], uvs[triangles.back()]);
      }
      if (area < 0.0)
      {
         for (auto& uv : uvs)
         {
            uv.x = -uv.x;
         }
      }
      relaxAsRigidAsPossible(positions, triangles, uvs, relax_iterations);
      for (std::size_t i = 0; i < uvs.size(); ++i)
      {
         out.uvs[chart_vertices[c][i]] = uvs[i];
      }
   }

   // charts of twins mirrored across X = 0 read the original's coordinates after packing
   std::vector<MirrorSource> mirrored;
   std::vector<int> twin_of(static_cast<std::size_t>(chart_count), -1);
   if (options.share_mirrored)
   {
      for (std::size_t a = 0; a < geometry.size(); ++a)
      {
         for (std::size_t b = a + 1; b < geometry.size(); ++b)
         {
            const auto& ga = geometry[a];
            const auto& gb = geometry[b];
            const float size = std::sqrt(static_cast<float>(ga.area));
            const glm::vec3 image(-gb.centre.x, gb.centre.y, gb.centre.z);
            if ((twin_of[a] >= 0) || (twin_of[b] >= 0) || (chart_keys[a].part < 0) || (chart_keys[b].part < 0) ||
                (std::abs(ga.centre.x) < mirror_distance_share * size) || (glm::length(image - ga.centre) > mirror_distance_share * size) ||
                (std::abs(ga.area - gb.area) > mirror_area_share * ga.area))
            {
               continue;
            }
            twin_of[b] = static_cast<int>(a);
            for (const auto v : chart_vertices[b])
            {
               const glm::vec3 p(-out.positions[v].x, out.positions[v].y, out.positions[v].z);
               MirrorSource best{v, ga.triangles.front(), glm::vec3(1, 0, 0)};
               float best_distance = 1e30f;
               for (const auto t : ga.triangles)
               {
                  const auto& pa = out.positions[out.indices[3 * t]];
                  const auto& pb = out.positions[out.indices[3 * t + 1]];
                  const auto& pc = out.positions[out.indices[3 * t + 2]];
                  const glm::vec3 w = closestBarycentric(p, pa, pb, pc);
                  const float distance = glm::length(w.x * pa + w.y * pb + w.z * pc - p);
                  if (distance < best_distance)
                  {
                     best_distance = distance;
                     best = MirrorSource{v, t, w};
                  }
               }
               mirrored.push_back(best);
               vertex_chart[v] = unpacked_chart;
            }
         }
      }
   }

   const auto packing = packCharts(out.uvs, vertex_chart, out.chart_count, out.indices, options.pack);
   if (!packing)
   {
      return std::unexpected("the charts do not fit into the texture; choose a larger texture size or less padding");
   }
   for (const auto& source : mirrored)
   {
      const auto* corner = &out.indices[3 * source.triangle];
      out.uvs[source.vertex] =
         source.weights.x * out.uvs[corner[0]] + source.weights.y * out.uvs[corner[1]] + source.weights.z * out.uvs[corner[2]];
   }
   result.fill = packing->fill;
   result.texels_per_mm = packing->texels_per_mm;
   result.rects = packing->rects;

   // stretch, in millimetres of texture at the common texel density
   const float mm_per_uv = static_cast<float>(options.pack.resolution) / std::max(packing->texels_per_mm, min_scale);
   result.triangle_stretch.resize(m.triangle_count);
   std::vector<float> triangle_measure(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      const auto* i = &out.indices[3 * t];
      const glm::vec2 s = scaleChanges(
         out.positions[i[0]],
         out.positions[i[1]],
         out.positions[i[2]],
         out.uvs[i[0]] * mm_per_uv,
         out.uvs[i[1]] * mm_per_uv,
         out.uvs[i[2]] * mm_per_uv
      );
      const float larger = std::log2(std::max(s.x, min_scale));
      const float smaller = std::log2(std::max(s.y, min_scale));
      result.triangle_stretch[t] = (std::abs(larger) > std::abs(smaller)) ? larger : smaller;
      triangle_measure[t] = std::max(s.x, 1.0f / std::max(s.y, min_scale));
   }
   std::map<int, int> charts_per_object;
   for (const auto& key : chart_keys)
   {
      ++charts_per_object[key.object];
   }
   static const char* const directions[] = {"+x", "-x", "+y", "-y", "+z", "-z"};
   for (std::size_t c = 0; c < geometry.size(); ++c)
   {
      const auto& key = chart_keys[c];
      AutoUnwrapChart report;
      const auto name = surface.object_names.find(key.object);
      report.name = (name != surface.object_names.end()) ? name->second : ("object " + std::to_string(key.object));
      if (key.part < 0)
      {
         report.name += std::string(" ") + directions[-1 - key.part];
      }
      else if (charts_per_object[key.object] > 1)
      {
         report.name += " " + std::to_string(key.part) + ((key.segment > 0) ? " end" : "");
      }
      report.object_id = key.object;
      report.part = std::max(key.part, -1);
      report.triangles = geometry[c].triangles.size();
      report.area_mm2 = geometry[c].area;
      report.seam_turn = turns[c];
      report.shares_mirror = twin_of[c] >= 0;
      std::vector<std::pair<float, double>> measures;
      double weighted = 0.0;
      for (const auto t : geometry[c].triangles)
      {
         measures.emplace_back(triangle_measure[t], m.areas[t]);
         weighted += triangle_measure[t] * m.areas[t];
      }
      report.stretch = static_cast<float>(weighted / std::max(geometry[c].area, 1e-12));
      std::ranges::sort(measures);
      double running = 0.0;
      for (const auto& [measure, area] : measures)
      {
         running += area;
         report.worst_stretch = measure;
         if (running >= worst_share * geometry[c].area)
         {
            break;
         }
      }
      result.charts.push_back(report);
   }
   return result;
}
