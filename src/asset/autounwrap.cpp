#include "asset/autounwrap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <glm/geometric.hpp>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <queue>
#include <unordered_map>
#include <unordered_set>

#include "asset/uvrelax.h"

namespace
{
constexpr int relax_iterations = 30;
// a chart laid out as a disc starts further from its relaxed shape
constexpr int disc_relax_iterations = 300;
// a piece of a part smaller than this share of the mesh, or of fewer triangles, joins the chart beside it
constexpr double min_piece_share = 0.002;
constexpr std::size_t min_piece_triangles = 4;
// small pieces join their neighbours in at most this many rounds (a piece may join another small one first)
constexpr int max_merge_rounds = 20;
// how much one mean edge length of border between charts costs against one sample that votes for the other chart
constexpr float border_weight = 2.5f;
constexpr int border_passes = 30;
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
// a part that lies as a disc round its front pole opens its back pole with cuts at these turns
constexpr std::array<float, 4> petal_turns{0.125f, 0.375f, 0.625f, 0.875f};
// a far pole closer to the chart's border than this share of its cap's depth is sunk into the part beside it
constexpr float sunk_pole_share = 0.25f;
// a part that lies as a disc round its front pole and sits on another part with an open rim (the muzzle on the head)
// gets this many darts from the rim, this far apart (turns) round the least seen side, each reaching this share of the
// way to the front
constexpr int dart_count = 3;
constexpr float dart_spacing = 0.2f;
constexpr float dart_share = 0.5f;
// a boundary loop goes all the way round its part (an open end, not a hole in the side) when it touches this many of
// round_bins equal turns
constexpr int round_bins = 8;
constexpr int round_bins_covered = 6;
// a cut keeps within about this share of its part's longest row of the line it follows; further away its edges cost
// more and more
constexpr float cut_band_share = 0.02f;
// an inner vertex whose corners add up to more than this many full turns gets a cut to the chart's edge
constexpr float ruffle_turns = 1.15f;
// a chart cut by facing direction is laid out by projecting it flat along that direction: every triangle in it must
// face that way at least this much (cosine of the angle), or the projection folds it over the others or squashes it
// to a line. A round part made of no shape's surface coordinates is split into several flat charts instead.
constexpr float min_projected_facing = 0.3f;
// overlaps are looked for at the texel centres of a grid of at least this many texels a side, so triangles smaller
// than a texel of a small texture are still seen
constexpr int min_overlap_grid = 1024;
constexpr int max_overlap_grid = 4096;
// how far a split piece that folds again when relaxed in the last round goes towards its relaxed layout instead,
// tried in turn; the last, none, always stays clean
constexpr std::array<float, 4> relax_fallback_shares{0.75f, 0.5f, 0.25f, 0.0f};
// a chart that folds when relaxed is split and relaxed again up to this many times; what still folds or stays
// stretched is then unfolded triangle by triangle
constexpr int split_rounds = 3;
// a texel centre this close to a triangle's edge (as a share of the way to the opposite corner) counts as on the edge,
// not inside, so triangles that only share an edge do not overlap
constexpr double overlap_edge_share = 1e-4;

struct ChartKey
{
   int object = -1;
   int part = -1;    //!< >= 0: the shape's part; below: -1 - the facing direction (0..5: +x, -x, +y, -y, +z, -z)
   int segment = 0;  //!< 1 beyond the narrowest ring of a part that pinches in (the head beyond the neck)
   bool operator==(const ChartKey&) const = default;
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

/// how much a surface with normal n faces the facing direction (0..5: +x, -x, +y, -y, +z, -z): the cosine between them
float facingShare(const glm::vec3& n, int direction)
{
   return ((direction % 2) ? -1.0f : 1.0f) * n[direction / 2];
}

/// true when a triangle facing n may go into the chart of key: a chart cut by facing direction only takes triangles that
/// lie flat when projected along it; a part laid out from its surface coordinates takes any
bool fitsKey(const glm::vec3& n, const ChartKey& key)
{
   return (key.part >= 0) || (facingShare(n, -1 - key.part) >= min_projected_facing);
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

/// where each part that pinches in splits (the neck between body and head): along beyond which segment 1 lies
using PinchSplits = std::map<std::pair<int, int>, float>;

PinchSplits pinchSplits(const Mesher& m, const AutoUnwrapSurface& surface, const std::vector<ChartKey>& keys)
{
   std::map<std::pair<int, int>, std::vector<std::uint32_t>> parts;
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      if (keys[t].part >= 0)
      {
         parts[{keys[t].object, keys[t].part}].push_back(t);
      }
   }
   PinchSplits splits;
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
      if (pinch >= 0)
      {
         splits[part] = (static_cast<float>(pinch) + 0.5f) * length / pinch_bins;
      }
   }
   return splits;
}

ChartKey sampleKey(const SurfaceCoordinateSample& s, const glm::vec3& normal, const PinchSplits& splits)
{
   if (s.part < 0)
   {
      return ChartKey{s.object_id, -1 - facing(normal)};
   }
   const auto split = splits.find({s.object_id, s.part});
   return ChartKey{s.object_id, s.part, ((split != splits.end()) && (s.along > split->second)) ? 1 : 0};
}

/// the chart each sample of a triangle (centre and corners) says it belongs to
std::vector<std::array<ChartKey, 4>> triangleVotes(const Mesher& m, const AutoUnwrapSurface& surface, const PinchSplits& splits)
{
   std::vector<std::array<ChartKey, 4>> votes(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      votes[t][0] = sampleKey(surface.centres[t], m.normals[t], splits);
      for (std::size_t i = 0; i < 3; ++i)
      {
         votes[t][i + 1] = sampleKey(surface.corners[3 * t + i], m.normals[t], splits);
      }
   }
   return votes;
}

/// the key most of a triangle's corners vote for, its centre's when they all differ
ChartKey majority(const std::array<ChartKey, 4>& votes)
{
   for (std::size_t i = 1; i < 4; ++i)
   {
      if (std::count(votes.begin() + 1, votes.end(), votes[i]) >= 2)
      {
         return votes[i];
      }
   }
   return votes[0];
}

/// the chart each triangle goes into: what its samples say, traded against short borders, so borders run smoothly
/// round the parts instead of zig-zagging with the samples where parts blend into each other
std::vector<ChartKey> triangleKeys(const Mesher& m, const AutoUnwrapSurface& surface)
{
   auto votes = triangleVotes(m, surface, {});
   std::vector<ChartKey> keys(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      keys[t] = majority(votes[t]);
   }
   votes = triangleVotes(m, surface, pinchSplits(m, surface, keys));
   double edge_sum = 0.0;
   for (const auto& [edge, triangles] : m.edge_triangles)
   {
      edge_sum += glm::length(m.mesh.positions[edge >> 32] - m.mesh.positions[edge & 0xffffffffu]);
   }
   const float mean_edge = static_cast<float>(edge_sum / std::max<std::size_t>(m.edge_triangles.size(), 1));
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      keys[t] = majority(votes[t]);
   }
   for (int pass = 0; pass < border_passes; ++pass)
   {
      bool changed = false;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         std::vector<std::pair<ChartKey, float>> around;
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t a, std::uint32_t b)
            { around.emplace_back(keys[other], glm::length(m.mesh.positions[a] - m.mesh.positions[b]) / mean_edge); }
         );
         const auto cost = [&](const ChartKey& key)
         {
            float sum = static_cast<float>(std::ranges::count_if(votes[t], [&](const ChartKey& vote) { return !(vote == key); }));
            for (const auto& [other, length] : around)
            {
               sum += (other == key) ? 0.0f : border_weight * length;
            }
            return sum;
         };
         auto best = keys[t];
         float best_cost = cost(best);
         for (const auto& [other, length] : around)
         {
            if (fitsKey(m.normals[t], other) && (cost(other) < best_cost))
            {
               best = other;
               best_cost = cost(other);
            }
         }
         changed = changed || !(best == keys[t]);
         keys[t] = best;
      }
      if (!changed)
      {
         break;
      }
   }
   return keys;
}

/// the connected pieces of one key each: the piece (its root triangle) of every triangle
std::vector<int> keyPieces(const Mesher& m, const std::vector<ChartKey>& keys)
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
   std::vector<int> piece(m.triangle_count);
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      piece[t] = find(parent, static_cast<int>(t));
   }
   return piece;
}

/// numbers the pieces (root triangle of each triangle) 0, 1, ... as charts
std::vector<int> chartNumbers(const std::vector<int>& piece, int& chart_count)
{
   std::unordered_map<int, int> numbers;
   std::vector<int> chart(piece.size());
   for (std::size_t t = 0; t < piece.size(); ++t)
   {
      chart[t] = numbers.try_emplace(piece[t], static_cast<int>(numbers.size())).first->second;
   }
   chart_count = static_cast<int>(numbers.size());
   return chart;
}

/// splits the triangles into connected charts of one key each; pieces too small to stand alone join the largest piece
/// beside them, whole, until none is left. A piece joins a piece of its own shape if it can, so the scraps of a small
/// shape cut by facing direction come together instead of joining the shape they sit on.
std::vector<int> connectedCharts(const Mesher& m, std::vector<ChartKey>& keys, int& chart_count)
{
   const double total = std::accumulate(m.areas.begin(), m.areas.end(), 0.0);
   auto piece = keyPieces(m, keys);
   for (int round = 0; round < max_merge_rounds; ++round)
   {
      std::unordered_map<int, double> piece_area;
      std::unordered_map<int, std::size_t> piece_size;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         piece_area[piece[t]] += m.areas[t];
         ++piece_size[piece[t]];
      }
      const auto leftover = [&](std::uint32_t t)
      { return (piece_area[piece[t]] < min_piece_share * total) || (piece_size[piece[t]] < min_piece_triangles); };
      // per leftover piece: the facing directions all its triangles fit (bit d for direction d), so it only joins a
      // chart it lies flat in
      std::unordered_map<int, unsigned> fitting;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         if (leftover(t))
         {
            auto& bits = fitting.try_emplace(piece[t], 0x3fu).first->second;
            for (int d = 0; d < 6; ++d)
            {
               if (!fitsKey(m.normals[t], ChartKey{keys[t].object, -1 - d}))
               {
                  bits &= ~(1u << d);
               }
            }
         }
      }
      const auto fits = [&](int own, const ChartKey& key) { return (key.part >= 0) || ((fitting[own] >> (-1 - key.part)) & 1u); };
      // per leftover piece: the largest piece beside it
      std::unordered_map<int, std::pair<double, ChartKey>> joins;
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         if (!leftover(t))
         {
            continue;
         }
         const int own = piece[t];
         auto& join = joins.try_emplace(own, -1.0, keys[t]).first->second;
         m.forNeighbours(
            t,
            [&](std::uint32_t other, std::uint32_t, std::uint32_t)
            {
               const double score = piece_area[piece[other]] + ((keys[other].object == keys[t].object) ? total : 0.0);
               if ((piece[other] != own) && (score > join.first) && fits(own, keys[other]))
               {
                  join = {score, keys[other]};
               }
            }
         );
      }
      if (joins.empty())
      {
         break;
      }
      for (std::uint32_t t = 0; t < m.triangle_count; ++t)
      {
         const auto join = joins.find(piece[t]);
         if (join != joins.end())
         {
            keys[t] = join->second.second;
         }
      }
      piece = keyPieces(m, keys);
   }
   return chartNumbers(piece, chart_count);
}

/// how much a line round a chart's part at each of seam_candidates turns would be seen (area weighted)
std::array<double, seam_candidates>
turnVisibility(const std::vector<std::uint32_t>& triangles, const Mesher& m, const AutoUnwrapSurface& surface)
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
   std::array<double, seam_candidates> cost{};
   for (std::size_t k = 0; k < cost.size(); ++k)
   {
      cost[k] = (weight[k] > 0.0) ? (seen[k] / weight[k]) : 1e9;
   }
   return cost;
}

/// the turn of a part's seam (share of a full turn) where it is least seen; 0 keeps the shape's own seam
float leastVisibleSeamTurn(const std::vector<std::uint32_t>& triangles, const Mesher& m, const AutoUnwrapSurface& surface)
{
   const auto cost = turnVisibility(triangles, m, surface);
   const auto best = static_cast<std::size_t>(std::ranges::min_element(cost) - cost.begin());
   return (cost[best] < seam_gain * cost[0]) ? (static_cast<float>(best) / seam_candidates) : 0.0f;
}

bool liesOn(const SurfaceCoordinateSample& s, const ChartKey& key)
{
   return (s.object_id == key.object) && (s.part == key.part);
}

/// the ends of a chart where its rows shrink towards a pole, and the relief cuts that open them
struct Cap
{
   float ring = 0.0f;                                 //!< rows shorter than this belong to a cap
   float start = std::numeric_limits<float>::max();   //!< along before which the start cap lies
   float end = std::numeric_limits<float>::lowest();  //!< along after which the end cap lies
   std::array<std::vector<float>, 2> cuts;            //!< the relief cuts' turns (after the seam's) in the start and end cap
   std::array<bool, 2> faces_front{};                 //!< the start and end cap face the camera
};

/// 0 in the start cap, 1 in the end cap, -1 outside both, for a point on a row of length ring
int capEnd(const Cap& cap, float ring, float along)
{
   if (ring >= cap.ring)
   {
      return -1;
   }
   return (along < cap.start) ? 0 : ((along > cap.end) ? 1 : -1);
}

/// each cap's relief cuts, where they are seen least, and whether it faces the front; no cuts at an open end (no pole)
/// or in a cap facing the front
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
         if (!liesOn(s, key) || (capEnd(cap, s.ring, s.along) != end))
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
      const bool is_cap = area > (min_cap_share * chart_area);
      cap.faces_front[static_cast<std::size_t>(end)] = is_cap && (facing_front > (front_cap_facing * area));
      const bool has_pole = is_cap && (shortest_row < (pole_ring_share * cap.ring / relief_ring_share));
      if (!has_pole || cap.faces_front[static_cast<std::size_t>(end)])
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

/// one chart's own vertices and edges, with each vertex's place on its part, for the cuts that open it
struct ChartMesh
{
   std::vector<std::uint32_t> vertices;                     //!< the mesh vertex of each chart vertex
   std::unordered_map<std::uint32_t, std::uint32_t> local;  //!< the chart vertex of each mesh vertex
   std::vector<std::vector<std::uint32_t>> neighbours;      //!< chart vertices joined by an edge of the chart
   std::vector<int> loop;                                   //!< the boundary loop a vertex lies on, -1 inside
   std::vector<float> around;                               //!< 0..1 round the part, the seam's turn applied
   std::vector<float> along;
   std::vector<float> ring;
};

/// the chart's vertices, edges and boundary loops (edges with one triangle of the chart)
ChartMesh chartMesh(const Mesher& m, const std::vector<std::uint32_t>& triangles)
{
   ChartMesh c;
   std::unordered_map<std::uint64_t, int> edge_uses;
   for (const auto t : triangles)
   {
      for (int i = 0; i < 3; ++i)
      {
         const auto v = m.vertex(t, i);
         if (c.local.try_emplace(v, static_cast<std::uint32_t>(c.vertices.size())).second)
         {
            c.vertices.push_back(v);
         }
         ++edge_uses[edgeKey(v, m.vertex(t, (i + 1) % 3))];
      }
   }
   c.neighbours.resize(c.vertices.size());
   std::vector<int> parent(c.vertices.size());
   std::iota(parent.begin(), parent.end(), 0);
   std::vector<bool> on_boundary(c.vertices.size(), false);
   for (const auto& [edge, uses] : edge_uses)
   {
      const auto a = c.local.at(static_cast<std::uint32_t>(edge >> 32));
      const auto b = c.local.at(static_cast<std::uint32_t>(edge & 0xffffffffu));
      c.neighbours[a].push_back(b);
      c.neighbours[b].push_back(a);
      if (uses != 2)
      {
         on_boundary[a] = on_boundary[b] = true;
         unite(parent, static_cast<int>(a), static_cast<int>(b));
      }
   }
   c.loop.assign(c.vertices.size(), -1);
   for (std::size_t v = 0; v < c.vertices.size(); ++v)
   {
      c.loop[v] = on_boundary[v] ? find(parent, static_cast<int>(v)) : -1;
   }
   return c;
}

/// each chart vertex's place on the chart's part: the mean of its corners that lie on the part; vertices with none
/// (where parts meet) take the mean of their neighbours
void placeChartVertices(
   ChartMesh& c,
   const Mesher& m,
   const AutoUnwrapSurface& surface,
   const std::vector<std::uint32_t>& triangles,
   const ChartKey& key,
   float turn
)
{
   const std::size_t count = c.vertices.size();
   std::vector<glm::vec2> direction(count, glm::vec2(0.0f));
   std::vector<float> along(count, 0.0f);
   std::vector<float> ring(count, 0.0f);
   std::vector<int> samples(count, 0);
   for (const auto t : triangles)
   {
      const auto& centre = surface.centres[t];
      for (int i = 0; i < 3; ++i)
      {
         const auto& s = surface.corners[3 * t + static_cast<std::uint32_t>(i)];
         // a corner whose sample landed on the far end of the part belongs to the other side
         const bool far = liesOn(centre, key) && (std::abs(s.along - centre.along) > 0.5f * std::max(s.part_length, min_scale));
         if (!liesOn(s, key) || far)
         {
            continue;
         }
         const auto v = c.local.at(m.vertex(t, i));
         const float angle = 2.0f * std::numbers::pi_v<float> * (s.around - turn);
         direction[v] += glm::vec2(std::cos(angle), std::sin(angle));
         along[v] += s.along;
         ring[v] += s.ring;
         ++samples[v];
      }
   }
   std::vector<bool> placed(count);
   for (std::size_t v = 0; v < count; ++v)
   {
      placed[v] = samples[v] > 0;
      if (placed[v])
      {
         along[v] /= static_cast<float>(samples[v]);
         ring[v] /= static_cast<float>(samples[v]);
      }
   }
   for (int pass = 0; pass < fill_passes; ++pass)
   {
      bool changed = false;
      auto next = placed;
      for (std::size_t v = 0; v < count; ++v)
      {
         if (placed[v])
         {
            continue;
         }
         int n = 0;
         for (const auto other : c.neighbours[v])
         {
            if (placed[other])
            {
               direction[v] += direction[other];
               along[v] += along[other];
               ring[v] += ring[other];
               ++n;
            }
         }
         if (n > 0)
         {
            along[v] /= static_cast<float>(n);
            ring[v] /= static_cast<float>(n);
            next[v] = changed = true;
         }
      }
      placed = std::move(next);
      if (!changed)
      {
         break;
      }
   }
   c.around.resize(count);
   for (std::size_t v = 0; v < count; ++v)
   {
      c.around[v] = fract(std::atan2(direction[v].y, direction[v].x) / (2.0f * std::numbers::pi_v<float>));
   }
   c.along = std::move(along);
   c.ring = std::move(ring);
}

/// where a chart's cuts start and end: a pole (one vertex) or an open end (all vertices of the boundary loop there)
struct ChartEnd
{
   std::vector<std::uint32_t> vertices;
   bool open = false;
};

/// true when a boundary loop goes all the way round the part, like the rim of a sleeve, not a hole in its side
bool loopGoesRound(const ChartMesh& c, int loop)
{
   std::array<bool, round_bins> covered{};
   for (std::size_t v = 0; v < c.vertices.size(); ++v)
   {
      if (c.loop[v] == loop)
      {
         covered[static_cast<std::size_t>(std::min(static_cast<int>(c.around[v] * round_bins), round_bins - 1))] = true;
      }
   }
   return std::ranges::count(covered, true) >= round_bins_covered;
}

/// the start and end of the part within the chart: its first and last vertex along the part, or the open rim there
std::array<ChartEnd, 2> chartEnds(const ChartMesh& c)
{
   const auto [first, last] = std::ranges::minmax_element(c.along);
   std::array<ChartEnd, 2> ends;
   const std::array<std::uint32_t, 2> extremes{
      static_cast<std::uint32_t>(first - c.along.begin()), static_cast<std::uint32_t>(last - c.along.begin())
   };
   for (std::size_t e = 0; e < 2; ++e)
   {
      const int loop = c.loop[extremes[e]];
      ends[e].open = (loop >= 0) && loopGoesRound(c, loop);
      if (!ends[e].open)
      {
         ends[e].vertices = {extremes[e]};
         continue;
      }
      for (std::uint32_t v = 0; v < c.vertices.size(); ++v)
      {
         if (c.loop[v] == loop)
         {
            ends[e].vertices.push_back(v);
         }
      }
   }
   return ends;
}

float edgeLength(const Mesher& m, const ChartMesh& c, std::uint32_t a, std::uint32_t b)
{
   return glm::length(m.mesh.positions[c.vertices[a]] - m.mesh.positions[c.vertices[b]]);
}

/// the shortest path along the chart's edges from a source to a target that keeps close to the line round the part
/// at turn line; blocked vertices (boundary, earlier cuts) are only passed at the path's ends. Empty when none exists.
std::vector<std::uint32_t> cutPath(
   const Mesher& m,
   const ChartMesh& c,
   const std::vector<std::uint32_t>& sources,
   const std::vector<bool>& blocked,
   const std::function<bool(std::uint32_t)>& is_target,
   float line
)
{
   const float band = cut_band_share * std::max(*std::ranges::max_element(c.ring), min_scale);
   const auto off_line = [&](std::uint32_t v) { return circularDistance(c.around[v], line) * c.ring[v] / band; };
   std::vector<float> distance(c.vertices.size(), std::numeric_limits<float>::max());
   std::vector<std::uint32_t> previous(c.vertices.size(), std::numeric_limits<std::uint32_t>::max());
   using Entry = std::pair<float, std::uint32_t>;
   std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
   for (const auto v : sources)
   {
      distance[v] = 0.0f;
      queue.emplace(0.0f, v);
   }
   while (!queue.empty())
   {
      const auto [d, v] = queue.top();
      queue.pop();
      if (d > distance[v])
      {
         continue;
      }
      if ((d > 0.0f) && is_target(v))
      {
         std::vector<std::uint32_t> path{v};
         while (previous[path.back()] != std::numeric_limits<std::uint32_t>::max())
         {
            path.push_back(previous[path.back()]);
         }
         return path;
      }
      if ((d > 0.0f) && blocked[v])
      {
         continue;
      }
      for (const auto other : c.neighbours[v])
      {
         if (blocked[other] && !is_target(other))
         {
            continue;
         }
         const float off = 0.5f * (off_line(v) + off_line(other));
         const float next = d + edgeLength(m, c, v, other) * (1.0f + off * off);
         if (next < distance[other])
         {
            distance[other] = next;
            previous[other] = v;
            queue.emplace(next, other);
         }
      }
   }
   return {};
}

void addCut(const ChartMesh& c, const std::vector<std::uint32_t>& path, std::vector<bool>& blocked, std::unordered_set<std::uint64_t>& cuts)
{
   for (std::size_t i = 0; i < path.size(); ++i)
   {
      blocked[path[i]] = true;
      if ((i + 1) < path.size())
      {
         cuts.insert(edgeKey(c.vertices[path[i]], c.vertices[path[i + 1]]));
      }
   }
}

/// opens a chart that goes round its part: the seam from its start to its end (unless it lies as a disc), then the
/// relief cuts from each pole
/// outward until the rows are long enough. Every cut touches earlier cuts or the boundary only where it starts and
/// ends, so no piece is cut off.
void cutChart(
   const Mesher& m,
   const ChartMesh& c,
   const std::array<ChartEnd, 2>& ends,
   const Cap& cap,
   bool with_seam,
   std::unordered_set<std::uint64_t>& cuts
)
{
   std::vector<bool> blocked(c.vertices.size());
   for (std::size_t v = 0; v < blocked.size(); ++v)
   {
      blocked[v] = c.loop[v] >= 0;
   }
   std::vector<bool> is_end(c.vertices.size(), false);
   for (const auto v : ends[1].vertices)
   {
      is_end[v] = true;
   }
   if (with_seam)
   {
      addCut(c, cutPath(m, c, ends[0].vertices, blocked, [&](std::uint32_t v) { return is_end[v]; }, 0.0f), blocked, cuts);
   }
   for (std::size_t e = 0; e < 2; ++e)
   {
      if (ends[e].open)
      {
         continue;
      }
      for (const float line : cap.cuts[e])
      {
         const auto outside_cap = [&](std::uint32_t v)
         { return !blocked[v] && (capEnd(cap, c.ring[v], c.along[v]) != static_cast<int>(e)); };
         addCut(c, cutPath(m, c, ends[e].vertices, blocked, outside_cap, line), blocked, cuts);
      }
   }
}

/// each chart vertex's distance along the chart's edges from the given vertices
std::vector<float> distancesFrom(const Mesher& m, const ChartMesh& c, const std::vector<std::uint32_t>& sources)
{
   std::vector<float> distance(c.vertices.size(), std::numeric_limits<float>::max());
   using Entry = std::pair<float, std::uint32_t>;
   std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
   for (const auto v : sources)
   {
      distance[v] = 0.0f;
      queue.emplace(0.0f, v);
   }
   while (!queue.empty())
   {
      const auto [d, v] = queue.top();
      queue.pop();
      if (d > distance[v])
      {
         continue;
      }
      for (const auto other : c.neighbours[v])
      {
         const float next = d + edgeLength(m, c, v, other);
         if (next < distance[other])
         {
            distance[other] = next;
            queue.emplace(next, other);
         }
      }
   }
   return distance;
}

/// cuts from each inner vertex whose corners add up to well over a full turn (a ruffle of slivers where a leg presses
/// into the body) to the nearest edge or cut of the chart: no flat layout can keep such a vertex inside without
/// turning triangles over, while on an edge its corners may spread as far as they need
void cutRuffles(const Mesher& m, const ChartMesh& c, const std::vector<std::uint32_t>& triangles, std::unordered_set<std::uint64_t>& cuts)
{
   std::vector<float> angle_sum(c.vertices.size(), 0.0f);
   for (const auto t : triangles)
   {
      for (int i = 0; i < 3; ++i)
      {
         const auto& p = m.mesh.positions[m.vertex(t, i)];
         const glm::vec3 u = m.mesh.positions[m.vertex(t, (i + 1) % 3)] - p;
         const glm::vec3 w = m.mesh.positions[m.vertex(t, (i + 2) % 3)] - p;
         angle_sum[c.local.at(m.vertex(t, i))] += std::atan2(glm::length(glm::cross(u, w)), glm::dot(u, w));
      }
   }
   std::vector<bool> reached(c.vertices.size());
   for (std::size_t v = 0; v < c.vertices.size(); ++v)
   {
      reached[v] = c.loop[v] >= 0;
      for (const auto other : c.neighbours[v])
      {
         reached[v] = reached[v] || cuts.contains(edgeKey(c.vertices[v], c.vertices[other]));
      }
   }
   for (std::uint32_t v = 0; v < c.vertices.size(); ++v)
   {
      if (reached[v] || (angle_sum[v] < ruffle_turns * 2.0f * std::numbers::pi_v<float>))
      {
         continue;
      }
      const auto distance = distancesFrom(m, c, {v});
      std::uint32_t nearest = v;
      for (std::uint32_t other = 0; other < c.vertices.size(); ++other)
      {
         if (reached[other] && ((nearest == v) || (distance[other] < distance[nearest])))
         {
            nearest = other;
         }
      }
      if (nearest == v)
      {
         continue;
      }
      // walk back from the nearest edge vertex along falling distance
      for (auto at = nearest; at != v;)
      {
         auto step = at;
         for (const auto other : c.neighbours[at])
         {
            if (distance[other] < distance[step])
            {
               step = other;
            }
         }
         if (step == at)
         {
            break;  // no lower neighbour (a zero-length edge): stop rather than loop for ever
         }
         cuts.insert(edgeKey(c.vertices[at], c.vertices[step]));
         reached[at] = true;
         at = step;
      }
      reached[v] = true;
   }
}

/// how a chart is laid out before it is relaxed
struct ChartStart
{
   ChartMesh mesh;
   int front_end = -1;         //!< >= 0: the end that faces the front; the chart lies as an uncut disc round it
   std::vector<float> radius;  //!< per chart vertex, for a disc: its distance from the disc's centre
};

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

/// true when two triangles overlap by more than a touch: no edge of either separates them (separating axis test)
bool trianglesOverlap(const std::array<glm::vec2, 3>& a, const std::array<glm::vec2, 3>& b, float tolerance)
{
   for (const auto* triangle : {&a, &b})
   {
      for (std::size_t i = 0; i < 3; ++i)
      {
         const glm::vec2 edge = (*triangle)[(i + 1) % 3] - (*triangle)[i];
         const glm::vec2 axis(-edge.y, edge.x);
         float a_low = std::numeric_limits<float>::max();
         float a_high = std::numeric_limits<float>::lowest();
         float b_low = a_low;
         float b_high = a_high;
         for (std::size_t k = 0; k < 3; ++k)
         {
            a_low = std::min(a_low, glm::dot(axis, a[k]));
            a_high = std::max(a_high, glm::dot(axis, a[k]));
            b_low = std::min(b_low, glm::dot(axis, b[k]));
            b_high = std::max(b_high, glm::dot(axis, b[k]));
         }
         const float slack = tolerance * glm::length(axis);
         if ((a_high <= b_low + slack) || (b_high <= a_low + slack))
         {
            return false;
         }
      }
   }
   return true;
}

/// flat triangles sorted into square cells, to find the ones a new triangle lands on
class FlatTriangleGrid
{
public:
   /// cell: about one mean edge long
   explicit FlatTriangleGrid(float cell) : _cell(std::max(cell, min_scale)), _tolerance(1e-3f * _cell)
   {
   }

   void add(const std::array<glm::vec2, 3>& triangle)
   {
      const auto index = _triangles.size();
      _triangles.push_back(triangle);
      cells(triangle, [&](std::uint64_t at) { _cells[at].push_back(index); });
   }

   /// true when the triangle overlaps one added before by more than a touch
   bool overlaps(const std::array<glm::vec2, 3>& triangle) const
   {
      bool found = false;
      cells(
         triangle,
         [&](std::uint64_t at)
         {
            const auto cell = _cells.find(at);
            for (std::size_t i = 0; !found && (cell != _cells.end()) && (i < cell->second.size()); ++i)
            {
               found = trianglesOverlap(triangle, _triangles[cell->second[i]], _tolerance);
            }
         }
      );
      return found;
   }

   /// the mean edge length of the triangles, for the cell size
   static float meanEdge(const std::vector<std::array<glm::vec2, 3>>& triangles)
   {
      double sum = 0.0;
      for (const auto& t : triangles)
      {
         sum += glm::length(t[1] - t[0]) + glm::length(t[2] - t[1]) + glm::length(t[0] - t[2]);
      }
      return static_cast<float>(sum / (3.0 * static_cast<double>(std::max<std::size_t>(triangles.size(), 1))));
   }

private:
   template <typename Visit>
   void cells(const std::array<glm::vec2, 3>& t, Visit visit) const
   {
      const glm::ivec2 low(glm::floor(glm::min(t[0], glm::min(t[1], t[2])) / _cell));
      const glm::ivec2 high(glm::floor(glm::max(t[0], glm::max(t[1], t[2])) / _cell));
      for (int y = low.y; y <= high.y; ++y)
      {
         for (int x = low.x; x <= high.x; ++x)
         {
            visit((static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(y));
         }
      }
   }

   float _cell;
   float _tolerance;
   std::vector<std::array<glm::vec2, 3>> _triangles;
   std::unordered_map<std::uint64_t, std::vector<std::size_t>> _cells;
};

/// true when a chart's flat layout turns a triangle over or lays one on another, so its bake would show twice
bool coversItself(const std::vector<glm::vec2>& uvs, const std::vector<std::uint32_t>& triangles)
{
   std::vector<std::array<glm::vec2, 3>> flat;
   for (std::size_t i = 0; (i + 2) < triangles.size(); i += 3)
   {
      flat.push_back({uvs[triangles[i]], uvs[triangles[i + 1]], uvs[triangles[i + 2]]});
      if (signedArea(flat.back()[0], flat.back()[1], flat.back()[2]) <= 0.0)
      {
         return true;
      }
   }
   FlatTriangleGrid grid(FlatTriangleGrid::meanEdge(flat));
   for (const auto& triangle : flat)
   {
      if (grid.overlaps(triangle))
      {
         return true;
      }
      grid.add(triangle);
   }
   return false;
}

/// a chart cut by facing direction lies flat when projected along it, but a surface that steps back over itself (the
/// underside of a grip curling in) can land on itself there: such a chart is grown again from its largest triangle,
/// taking each neighbour that does not land on a triangle it already holds, and what is left starts a further chart
std::vector<int> splitSelfCoveringCharts(const Mesher& m, std::vector<ChartKey>& keys, const std::vector<int>& chart, int& chart_count)
{
   std::vector<std::vector<std::uint32_t>> members(static_cast<std::size_t>(chart_count));
   for (std::uint32_t t = 0; t < m.triangle_count; ++t)
   {
      members[static_cast<std::size_t>(chart[t])].push_back(t);
   }
   bool split = false;
   for (const auto& triangles : members)
   {
      const ChartKey key = keys[triangles.front()];
      if (key.part >= 0)
      {
         continue;
      }
      const int direction = -1 - key.part;
      std::unordered_map<std::uint32_t, std::array<glm::vec2, 3>> flat;
      std::vector<std::array<glm::vec2, 3>> all;
      for (const auto t : triangles)
      {
         auto& corners = flat[t];
         for (int i = 0; i < 3; ++i)
         {
            corners[static_cast<std::size_t>(i)] = projected(m.mesh.positions[m.vertex(t, i)], direction);
         }
         all.push_back(corners);
      }
      const float cell = FlatTriangleGrid::meanEdge(all);
      std::unordered_map<std::uint32_t, int> piece_of;
      auto by_size = triangles;
      std::ranges::sort(by_size, std::greater<>(), [&](std::uint32_t t) { return m.areas[t]; });
      int pieces = 0;
      for (const auto seed : by_size)
      {
         if (piece_of.contains(seed))
         {
            continue;
         }
         const int piece = pieces++;
         FlatTriangleGrid grid(cell);
         std::queue<std::uint32_t> queue;
         const auto take = [&](std::uint32_t t)
         {
            piece_of[t] = piece;
            grid.add(flat.at(t));
            queue.push(t);
         };
         take(seed);
         while (!queue.empty())
         {
            const auto t = queue.front();
            queue.pop();
            m.forNeighbours(
               t,
               [&](std::uint32_t other, std::uint32_t, std::uint32_t)
               {
                  if (flat.contains(other) && !piece_of.contains(other) && !grid.overlaps(flat.at(other)))
                  {
                     take(other);
                  }
               }
            );
         }
      }
      if (pieces > 1)
      {
         split = true;
         for (const auto t : triangles)
         {
            keys[t].segment = piece_of.at(t);
         }
      }
   }
   return split ? chartNumbers(keyPieces(m, keys), chart_count) : chart;
}

/// how many triangles cover a texel centre of a size x size grid that another triangle covers too; triangles whose
/// chart is left out (twins sharing texels on purpose) are not looked at
std::size_t overlappingTriangles(const UvMesh& mesh, const std::vector<bool>& left_out, int size)
{
   std::vector<int> owner(static_cast<std::size_t>(size) * static_cast<std::size_t>(size), -1);
   std::vector<bool> overlaps(mesh.indices.size() / 3, false);
   for (std::size_t t = 0; t < overlaps.size(); ++t)
   {
      if (left_out[mesh.chart[t]])
      {
         continue;
      }
      const glm::vec2 a = mesh.uvs[mesh.indices[3 * t]] * static_cast<float>(size);
      const glm::vec2 b = mesh.uvs[mesh.indices[3 * t + 1]] * static_cast<float>(size);
      const glm::vec2 c = mesh.uvs[mesh.indices[3 * t + 2]] * static_cast<float>(size);
      const double area = signedArea(a, b, c);
      if (area == 0.0)
      {
         continue;
      }
      const glm::ivec2 low = glm::max(glm::ivec2(glm::floor(glm::min(a, glm::min(b, c)))), glm::ivec2(0));
      const glm::ivec2 high = glm::min(glm::ivec2(glm::floor(glm::max(a, glm::max(b, c)))), glm::ivec2(size - 1));
      for (int y = low.y; y <= high.y; ++y)
      {
         for (int x = low.x; x <= high.x; ++x)
         {
            const glm::vec2 p(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            if ((signedArea(p, b, c) / area <= overlap_edge_share) || (signedArea(a, p, c) / area <= overlap_edge_share) ||
                (signedArea(a, b, p) / area <= overlap_edge_share))
            {
               continue;
            }
            auto& texel = owner[static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)];
            if (texel >= 0)
            {
               overlaps[static_cast<std::size_t>(texel)] = true;
               overlaps[t] = true;
            }
            texel = static_cast<int>(t);
         }
      }
   }
   return static_cast<std::size_t>(std::ranges::count(overlaps, true));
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

/// each chart's triangles, area and centre
std::vector<ChartGeometry> chartGeometry(const UvMesh& out, const std::vector<double>& areas)
{
   std::vector<ChartGeometry> geometry(out.chart_count);
   for (std::uint32_t t = 0; t < out.chart.size(); ++t)
   {
      auto& g = geometry[out.chart[t]];
      g.triangles.push_back(t);
      g.area += areas[t];
      g.centre += static_cast<float>(areas[t]) *
                  (out.positions[out.indices[3 * t]] + out.positions[out.indices[3 * t + 1]] + out.positions[out.indices[3 * t + 2]]) /
                  3.0f;
   }
   for (auto& g : geometry)
   {
      g.centre /= static_cast<float>(std::max(g.area, 1e-12));
   }
   return geometry;
}

/// the area weighted mean of max(s1, 1 / s2) over a chart's triangles, with its coordinates in millimetres
float chartStretch(const UvMesh& out, const std::vector<std::uint32_t>& triangles, const std::vector<double>& areas)
{
   double weighted = 0.0;
   double area = 0.0;
   for (const auto t : triangles)
   {
      const auto* i = &out.indices[3 * t];
      const glm::vec2 s =
         scaleChanges(out.positions[i[0]], out.positions[i[1]], out.positions[i[2]], out.uvs[i[0]], out.uvs[i[1]], out.uvs[i[2]]);
      weighted += std::max(s.x, 1.0f / std::max(s.y, min_scale)) * areas[t];
      area += areas[t];
   }
   return static_cast<float>(weighted / std::max(area, 1e-12));
}

/// a triangle laid flat as its own shape, corner 0 at the origin, corner 1 on +x, counter-clockwise
std::array<glm::vec2, 3> ownShape(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
{
   const glm::vec3 ab = b - a;
   const glm::vec3 ac = c - a;
   const float length = std::max(glm::length(ab), min_scale);
   const float along = glm::dot(ac, ab) / length;
   return {
      glm::vec2(0.0f),
      glm::vec2(length, 0.0f),
      glm::vec2(along, std::max(std::sqrt(std::max(glm::dot(ac, ac) - along * along, 0.0f)), min_scale))
   };
}

/// what is left of a chart that relaxing could not lay out cleanly, laid out again: each piece starts from its largest
/// triangle as its own shape and unfolds across its edges, every triangle as its own shape, as long as none lands on
/// another; a triangle closing a loop joins when it lies the right way round and is not stretched too much. Returns the
/// piece of each triangle (0, 1, ...) and each piece's coordinates per vertex.
std::pair<std::unordered_map<std::uint32_t, std::uint32_t>, std::vector<std::unordered_map<std::uint32_t, glm::vec2>>> unfoldChart(
   const UvMesh& out,
   const std::vector<std::uint32_t>& triangles,
   const std::unordered_map<std::uint64_t, std::vector<std::uint32_t>>& edge_triangles,
   const std::vector<double>& areas
)
{
   const auto corner = [&](std::uint32_t t, int i) { return out.indices[3 * t + static_cast<std::uint32_t>(i)]; };
   std::vector<std::array<glm::vec2, 3>> shapes;
   for (const auto t : triangles)
   {
      shapes.push_back(ownShape(out.positions[corner(t, 0)], out.positions[corner(t, 1)], out.positions[corner(t, 2)]));
   }
   const float cell = FlatTriangleGrid::meanEdge(shapes);
   const std::unordered_set<std::uint32_t> members(triangles.begin(), triangles.end());
   std::unordered_map<std::uint32_t, std::uint32_t> piece_of;
   std::vector<std::unordered_map<std::uint32_t, glm::vec2>> placed;
   auto by_size = triangles;
   std::ranges::sort(by_size, std::greater<>(), [&](std::uint32_t t) { return areas[t]; });
   for (const auto seed : by_size)
   {
      if (piece_of.contains(seed))
      {
         continue;
      }
      const auto piece = static_cast<std::uint32_t>(placed.size());
      auto& uv = placed.emplace_back();
      FlatTriangleGrid grid(cell);
      const auto shape = ownShape(out.positions[corner(seed, 0)], out.positions[corner(seed, 1)], out.positions[corner(seed, 2)]);
      for (int i = 0; i < 3; ++i)
      {
         uv[corner(seed, i)] = shape[static_cast<std::size_t>(i)];
      }
      grid.add(shape);
      piece_of[seed] = piece;
      std::queue<std::uint32_t> queue;
      queue.push(seed);
      while (!queue.empty())
      {
         const auto t = queue.front();
         queue.pop();
         for (int e = 0; e < 3; ++e)
         {
            for (const auto other : edge_triangles.at(edgeKey(corner(t, e), corner(t, (e + 1) % 3))))
            {
               if (!members.contains(other) || piece_of.contains(other))
               {
                  continue;
               }
               // the corner of other not on the shared edge, and its own shape turned onto the edge's placed ends
               int free = 0;
               while ((corner(other, free) == corner(t, e)) || (corner(other, free) == corner(t, (e + 1) % 3)))
               {
                  ++free;
               }
               const int a = (free + 1) % 3;
               const int b = (free + 2) % 3;
               const auto own = ownShape(out.positions[corner(other, 0)], out.positions[corner(other, 1)], out.positions[corner(other, 2)]);
               const glm::vec2 from = own[static_cast<std::size_t>(b)] - own[static_cast<std::size_t>(a)];
               const glm::vec2 to = uv.at(corner(other, b)) - uv.at(corner(other, a));
               const float angle = std::atan2(to.y, to.x) - std::atan2(from.y, from.x);
               const auto turned = [&](const glm::vec2& p)
               {
                  const glm::vec2 d = p - own[static_cast<std::size_t>(a)];
                  return uv.at(corner(other, a)) +
                         glm::vec2(std::cos(angle) * d.x - std::sin(angle) * d.y, std::sin(angle) * d.x + std::cos(angle) * d.y);
               };
               const auto existing = uv.find(corner(other, free));
               const glm::vec2 third = (existing != uv.end()) ? existing->second : turned(own[static_cast<std::size_t>(free)]);
               std::array<glm::vec2, 3> flat;
               flat[static_cast<std::size_t>(free)] = third;
               flat[static_cast<std::size_t>(a)] = uv.at(corner(other, a));
               flat[static_cast<std::size_t>(b)] = uv.at(corner(other, b));
               if ((signedArea(flat[0], flat[1], flat[2]) <= 0.0) || grid.overlaps(flat))
               {
                  continue;
               }
               if (existing != uv.end())
               {
                  const glm::vec2 s = scaleChanges(
                     out.positions[corner(other, 0)],
                     out.positions[corner(other, 1)],
                     out.positions[corner(other, 2)],
                     flat[0],
                     flat[1],
                     flat[2]
                  );
                  if (std::max(s.x, 1.0f / std::max(s.y, min_scale)) > auto_unwrap_max_stretch)
                  {
                     continue;
                  }
               }
               uv[corner(other, free)] = third;
               grid.add(flat);
               piece_of[other] = piece;
               queue.push(other);
            }
         }
      }
   }
   return {piece_of, placed};
}

/// the last resort for a chart whose relaxed layout still turns a triangle over or lays one on another (a part's
/// coordinates folding round a pole). While unfold is false it is grown again from its largest triangle, taking each
/// neighbour that lies the right way round and on no triangle it already holds, and what is left starts further charts,
/// which keep their relaxed coordinates. With unfold, such a chart, and one relaxing left stretched more than
/// auto_unwrap_max_stretch, is laid out again by unfoldChart. Returns, per chart after the split, the chart it came from.
std::vector<std::uint32_t> splitCoveringCharts(
   UvMesh& out,
   std::vector<std::uint32_t>& vertex_chart,
   const std::vector<ChartGeometry>& geometry,
   const std::vector<double>& areas,
   bool unfold
)
{
   std::vector<std::uint32_t> origin(out.chart_count);
   std::iota(origin.begin(), origin.end(), 0u);
   std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edge_triangles;
   for (std::uint32_t t = 0; t < out.chart.size(); ++t)
   {
      for (int i = 0; i < 3; ++i)
      {
         edge_triangles[edgeKey(out.indices[3 * t + i], out.indices[3 * t + (i + 1) % 3])].push_back(t);
      }
   }
   const auto flat = [&](std::uint32_t t) -> std::array<glm::vec2, 3>
   { return {out.uvs[out.indices[3 * t]], out.uvs[out.indices[3 * t + 1]], out.uvs[out.indices[3 * t + 2]]}; };
   for (std::uint32_t c = 0; c < geometry.size(); ++c)
   {
      const auto& triangles = geometry[c].triangles;
      std::vector<std::uint32_t> corners;
      for (const auto t : triangles)
      {
         corners.insert(corners.end(), {out.indices[3 * t], out.indices[3 * t + 1], out.indices[3 * t + 2]});
      }
      if (triangles.empty() ||
          (!coversItself(out.uvs, corners) && !(unfold && (chartStretch(out, triangles, areas) > auto_unwrap_max_stretch))))
      {
         continue;
      }
      // the piece (0, 1, ...) of each triangle, and with unfold each piece's coordinates per vertex
      std::unordered_map<std::uint32_t, std::uint32_t> piece_of;
      std::vector<std::unordered_map<std::uint32_t, glm::vec2>> unfolded;
      if (unfold)
      {
         std::tie(piece_of, unfolded) = unfoldChart(out, triangles, edge_triangles, areas);
      }
      else
      {
         std::vector<std::array<glm::vec2, 3>> all;
         for (const auto t : triangles)
         {
            all.push_back(flat(t));
         }
         const float cell = FlatTriangleGrid::meanEdge(all);
         auto by_size = triangles;
         std::ranges::sort(
            by_size, std::greater<>(), [&](std::uint32_t t) { return std::abs(signedArea(flat(t)[0], flat(t)[1], flat(t)[2])); }
         );
         std::uint32_t pieces = 0;
         for (const auto seed : by_size)
         {
            if (piece_of.contains(seed))
            {
               continue;
            }
            const auto piece = pieces++;
            piece_of[seed] = piece;
            const auto seed_corners = flat(seed);
            if (signedArea(seed_corners[0], seed_corners[1], seed_corners[2]) <= 0.0)
            {
               continue;  // alone until it is unfolded
            }
            FlatTriangleGrid grid(cell);
            grid.add(seed_corners);
            std::queue<std::uint32_t> queue;
            queue.push(seed);
            while (!queue.empty())
            {
               const auto t = queue.front();
               queue.pop();
               for (int i = 0; i < 3; ++i)
               {
                  for (const auto other : edge_triangles.at(edgeKey(out.indices[3 * t + i], out.indices[3 * t + (i + 1) % 3])))
                  {
                     const auto corners_of_other = flat(other);
                     if ((out.chart[other] != c) || piece_of.contains(other) ||
                         (signedArea(corners_of_other[0], corners_of_other[1], corners_of_other[2]) <= 0.0) ||
                         grid.overlaps(corners_of_other))
                     {
                        continue;
                     }
                     piece_of[other] = piece;
                     grid.add(corners_of_other);
                     queue.push(other);
                  }
               }
            }
         }
      }
      // piece 0 keeps the chart's number; a corner shared by pieces is copied for every piece but the first that uses it
      std::vector<std::uint32_t> number;
      std::unordered_map<std::uint64_t, std::uint32_t> copies;
      std::unordered_map<std::uint32_t, std::uint32_t> keeper;
      for (const auto t : triangles)
      {
         const auto piece = piece_of.at(t);
         while (number.size() <= piece)
         {
            number.push_back(number.empty() ? c : out.chart_count++);
            if (number.size() > 1)
            {
               origin.push_back(c);
            }
         }
         out.chart[t] = number[piece];
         for (int i = 0; i < 3; ++i)
         {
            auto& v = out.indices[3 * t + i];
            const auto original = v;
            if (keeper.try_emplace(v, piece).first->second == piece)
            {
               vertex_chart[v] = number[piece];
            }
            else
            {
               const auto [copy, added] =
                  copies.try_emplace((static_cast<std::uint64_t>(v) << 32) | piece, static_cast<std::uint32_t>(out.positions.size()));
               if (added)
               {
                  out.positions.push_back(out.positions[v]);
                  out.uvs.push_back(out.uvs[v]);
                  out.source_index.push_back(out.source_index[v]);
                  vertex_chart.push_back(number[piece]);
               }
               v = copy->second;
            }
            if (unfold)
            {
               out.uvs[v] = unfolded[piece].at(original);
            }
         }
      }
   }
   return origin;
}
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
   auto chart = splitSelfCoveringCharts(m, keys, connectedCharts(m, keys, chart_count), chart_count);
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
      if ((keys[t].part >= 0) && liesOn(surface.centres[t], keys[t]) && (surface.centres[t].ring >= cap.ring))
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

   // each chart round a part is opened by cuts along its edges, or lies as an uncut disc round an end facing the front
   std::vector<ChartStart> starts(static_cast<std::size_t>(chart_count));
   std::unordered_set<std::uint64_t> cuts;
   for (std::size_t c = 0; c < starts.size(); ++c)
   {
      if (chart_keys[c].part < 0)
      {
         continue;
      }
      auto& start = starts[c];
      start.mesh = chartMesh(m, chart_triangles[c]);
      placeChartVertices(start.mesh, m, surface, chart_triangles[c], chart_keys[c], turns[c]);
      const auto ends = chartEnds(start.mesh);
      for (std::size_t e = 0; e < 2; ++e)
      {
         if (caps[c].faces_front[e] && !caps[c].faces_front[1 - e])
         {
            start.front_end = static_cast<int>(e);
         }
      }
      if (start.front_end < 0)
      {
         cutChart(m, start.mesh, ends, caps[c], true, cuts);
         cutRuffles(m, start.mesh, chart_triangles[c], cuts);
         continue;
      }
      // a disc whose far end closes in a pole (a flat ear) opens there like a flower
      const auto far_end = static_cast<std::size_t>(1 - start.front_end);
      if (!ends[far_end].open)
      {
         Cap petals = caps[c];
         petals.cuts[1 - far_end].clear();
         petals.cuts[far_end] = {petal_turns.begin(), petal_turns.end()};
         // a pole sunk into the part the chart grows from (the back of an ear in the head) lies at the chart's border:
         // one slit from the border through it opens the chart; petals there would run side by side and cut slivers
         const auto pole = ends[far_end].vertices.front();
         std::vector<std::uint32_t> border;
         std::vector<bool> blocked(start.mesh.vertices.size());
         for (std::uint32_t v = 0; v < start.mesh.vertices.size(); ++v)
         {
            blocked[v] = start.mesh.loop[v] >= 0;
            if (blocked[v])
            {
               border.push_back(v);
            }
         }
         const float cap_depth = std::abs(start.mesh.along[pole] - ((far_end == 0) ? caps[c].start : caps[c].end));
         if (!border.empty() && (distancesFrom(m, start.mesh, border)[pole] < (sunk_pole_share * cap_depth)))
         {
            petals.cuts[far_end].resize(1);
            if (!blocked[pole])
            {
               addCut(
                  start.mesh,
                  cutPath(
                     m, start.mesh, {pole}, blocked, [&](std::uint32_t v) { return start.mesh.loop[v] >= 0; }, petal_turns.front()
                  ),
                  blocked,
                  cuts
               );
            }
         }
         cutChart(m, start.mesh, ends, petals, false, cuts);
      }
      // a disc whose far end is an open rim (the muzzle on the head) gets darts from the rim inward where it is seen
      // least, so the rim can spread without stretching; they stop well before the front
      else
      {
         const float rim = start.mesh.along[ends[far_end].vertices.front()];
         const float front = start.mesh.along[ends[static_cast<std::size_t>(start.front_end)].vertices.front()];
         std::vector<bool> blocked(start.mesh.vertices.size());
         for (std::size_t v = 0; v < blocked.size(); ++v)
         {
            blocked[v] = start.mesh.loop[v] >= 0;
         }
         const auto cost = turnVisibility(chart_triangles[c], m, surface);
         const float hidden = static_cast<float>(std::ranges::min_element(cost) - cost.begin()) / seam_candidates - turns[c];
         for (int d = 0; d < dart_count; ++d)
         {
            const float line = fract(hidden + ((d % 2) ? -1.0f : 1.0f) * static_cast<float>((d + 1) / 2) * dart_spacing);
            const auto deep_enough = [&](std::uint32_t v)
            { return !blocked[v] && (std::abs(start.mesh.along[v] - rim) >= dart_share * std::abs(front - rim)); };
            addCut(start.mesh, cutPath(m, start.mesh, ends[far_end].vertices, blocked, deep_enough, line), blocked, cuts);
         }
      }
      // an open end at the centre leaves a hole as wide as its rim
      const auto& centre = ends[static_cast<std::size_t>(start.front_end)];
      float hole = 0.0f;
      if (centre.open)
      {
         for (const auto v : centre.vertices)
         {
            hole += start.mesh.ring[v];
         }
         hole /= 2.0f * std::numbers::pi_v<float> * static_cast<float>(centre.vertices.size());
      }
      start.radius = distancesFrom(m, start.mesh, centre.vertices);
      for (auto& radius : start.radius)
      {
         radius += hole;
      }
   }

   // corners of one vertex stay together across the edges of their chart that are not cut
   std::vector<int> parent(3 * m.triangle_count);
   std::iota(parent.begin(), parent.end(), 0);
   for (const auto& [edge, triangles] : m.edge_triangles)
   {
      if ((triangles.size() != 2) || (chart[triangles[0]] != chart[triangles[1]]) || cuts.contains(edge))
      {
         continue;
      }
      for (const auto v : {static_cast<std::uint32_t>(edge >> 32), static_cast<std::uint32_t>(edge & 0xffffffffu)})
      {
         unite(
            parent,
            static_cast<int>(3 * triangles[0] + m.slotOf(triangles[0], v)),
            static_cast<int>(3 * triangles[1] + m.slotOf(triangles[1], v))
         );
      }
   }

   AutoUnwrapResult result;
   auto& out = result.mesh;
   out.chart_count = static_cast<std::uint32_t>(chart_count);
   out.indices.resize(mesh.indices.size());
   out.chart.assign(chart.begin(), chart.end());
   std::vector<std::uint32_t> vertex_chart;
   std::unordered_map<int, std::uint32_t> vertex_of_root;
   std::vector<glm::vec2> sums;
   std::vector<int> sum_count;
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
         sum_count.push_back(0);
      }
      out.indices[corner] = v;
      if (keys[t].part < 0)
      {
         sums[v] += projected(mesh.positions[mesh.indices[corner]], -1 - keys[t].part);
         ++sum_count[v];
      }
   }

   // the start of the relaxation: rows laid side by side, the turn round the part counted on from vertex to vertex so
   // it runs continuously up to the cuts; a disc in polar coordinates
   out.uvs.resize(out.positions.size());
   std::vector<std::vector<std::uint32_t>> neighbours(out.positions.size());
   for (std::size_t i = 0; i < out.indices.size(); ++i)
   {
      neighbours[out.indices[i]].push_back(out.indices[(i / 3) * 3 + (i + 1) % 3]);
   }
   const auto chart_vertex = [&](std::uint32_t v) { return starts[vertex_chart[v]].mesh.local.at(out.source_index[v]); };
   std::vector<std::uint32_t> unrolled_order;
   for (std::uint32_t v = 0; v < out.positions.size(); ++v)
   {
      const auto& start = starts[vertex_chart[v]];
      if (chart_keys[vertex_chart[v]].part < 0)
      {
         out.uvs[v] = sums[v] / static_cast<float>(std::max(sum_count[v], 1));
      }
      else if (start.front_end >= 0)
      {
         const auto local = chart_vertex(v);
         const float angle = 2.0f * std::numbers::pi_v<float> * start.mesh.around[local];
         out.uvs[v] = start.radius[local] * glm::vec2(std::cos(angle), std::sin(angle));
      }
      else
      {
         unrolled_order.push_back(v);
      }
   }
   // count on from the longest rows, where the turn round the part is surest
   std::ranges::sort(unrolled_order, std::greater<>(), [&](std::uint32_t v) { return starts[vertex_chart[v]].mesh.ring[chart_vertex(v)]; });
   std::vector<float> around(out.positions.size(), 0.0f);
   std::vector<bool> reached(out.positions.size(), false);
   for (const auto first : unrolled_order)
   {
      if (reached[first])
      {
         continue;
      }
      reached[first] = true;
      around[first] = starts[vertex_chart[first]].mesh.around[chart_vertex(first)];
      std::queue<std::uint32_t> queue;
      queue.push(first);
      while (!queue.empty())
      {
         const auto v = queue.front();
         queue.pop();
         for (const auto other : neighbours[v])
         {
            if (reached[other])
            {
               continue;
            }
            const float own = starts[vertex_chart[other]].mesh.around[chart_vertex(other)];
            around[other] = own + std::round(around[v] - own);
            reached[other] = true;
            queue.push(other);
         }
      }
   }
   for (const auto v : unrolled_order)
   {
      const auto& placed = starts[vertex_chart[v]].mesh;
      const auto local = chart_vertex(v);
      out.uvs[v] = glm::vec2((around[v] - 0.5f) * placed.ring[local], placed.along[local]);
   }

   // relax each chart, the right way round
   auto geometry = chartGeometry(out, m.areas);
   std::vector<std::vector<std::uint32_t>> chart_vertices(static_cast<std::size_t>(chart_count));
   for (std::uint32_t v = 0; v < vertex_chart.size(); ++v)
   {
      chart_vertices[vertex_chart[v]].push_back(v);
   }
   std::vector<std::uint32_t> local;
   // relaxes chart c; a chart that must stay clean goes only as far towards its relaxed layout as it does not fold
   const auto relax = [&](std::size_t c, int iterations, bool stay_clean)
   {
      local.resize(out.positions.size());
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
      for (const auto t : geometry[c].triangles)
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
      const auto unrelaxed = uvs;
      relaxAsRigidAsPossible(positions, triangles, uvs, iterations);
      if (stay_clean && coversItself(uvs, triangles) && !coversItself(unrelaxed, triangles))
      {
         const auto relaxed = uvs;
         for (const float share : relax_fallback_shares)
         {
            for (std::size_t i = 0; i < uvs.size(); ++i)
            {
               uvs[i] = glm::mix(unrelaxed[i], relaxed[i], share);
            }
            if (!coversItself(uvs, triangles))
            {
               break;
            }
         }
      }
      for (std::size_t i = 0; i < uvs.size(); ++i)
      {
         out.uvs[chart_vertices[c][i]] = uvs[i];
      }
   };
   // relaxing towards the surface's own angles can fold a chart where the surface is saddle shaped (the rim of a
   // flat projection, a part's coordinates round a pole); such charts are split below
   for (std::size_t c = 0; c < geometry.size(); ++c)
   {
      relax(c, (starts[c].front_end >= 0) ? disc_relax_iterations : relax_iterations, false);
   }

   // what relaxing could not lay out without folding is split into charts that do not, which relax once more; a piece
   // that folds again is split again, and in the last round only relaxes as far as it stays clean
   for (int round = 0; round <= split_rounds; ++round)
   {
      const auto origin = splitCoveringCharts(out, vertex_chart, geometry, m.areas, round == split_rounds);
      const auto unsplit = geometry.size();
      if (origin.size() == unsplit)
      {
         round = std::max(round, split_rounds - 1);  // nothing more to grow: straight on to unfolding what is left
         continue;
      }
      chart_count = static_cast<int>(out.chart_count);
      for (std::size_t c = unsplit; c < origin.size(); ++c)
      {
         chart_keys.push_back(chart_keys[origin[c]]);
         turns.push_back(turns[origin[c]]);
      }
      geometry = chartGeometry(out, m.areas);
      chart.assign(out.chart.begin(), out.chart.end());
      chart_vertices.assign(out.chart_count, {});
      for (std::uint32_t v = 0; v < vertex_chart.size(); ++v)
      {
         chart_vertices[vertex_chart[v]].push_back(v);
      }
      const std::set<std::uint32_t> split(origin.begin() + static_cast<std::ptrdiff_t>(unsplit), origin.end());
      for (std::size_t c = 0; (round < split_rounds) && (c < origin.size()); ++c)
      {
         if (((c >= unsplit) || split.contains(static_cast<std::uint32_t>(c))) && (geometry[c].triangles.size() > 1))
         {
            relax(c, disc_relax_iterations, (round + 1) == split_rounds);
         }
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
      report.flipped_triangles = static_cast<std::size_t>(std::ranges::count_if(
         geometry[c].triangles,
         [&](std::uint32_t t)
         {
            const auto* i = &out.indices[3 * t];
            return signedArea(out.uvs[i[0]], out.uvs[i[1]], out.uvs[i[2]]) < 0.0;
         }
      ));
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
      if (!report.shares_mirror)
      {
         result.mirrored_triangles += report.flipped_triangles;
      }
      result.charts.push_back(report);
   }
   std::vector<bool> shares_texels(static_cast<std::size_t>(chart_count));
   for (std::size_t c = 0; c < shares_texels.size(); ++c)
   {
      shares_texels[c] = twin_of[c] >= 0;
   }
   result.overlapping_triangles =
      overlappingTriangles(out, shares_texels, std::clamp(options.pack.resolution, min_overlap_grid, max_overlap_grid));
   return result;
}

std::vector<std::string> autoUnwrapProblems(const AutoUnwrapResult& result)
{
   std::vector<std::string> problems;
   if (result.mirrored_triangles > 0)
   {
      problems.push_back(std::to_string(result.mirrored_triangles) + " triangles lie mirrored in the texture");
   }
   if (result.overlapping_triangles > 0)
   {
      problems.push_back(std::to_string(result.overlapping_triangles) + " triangles overlap others in the texture");
   }
   for (const auto& chart : result.charts)
   {
      if (chart.stretch > auto_unwrap_max_stretch)
      {
         char stretch[32];
         std::snprintf(stretch, sizeof(stretch), "%.1f", chart.stretch);
         problems.push_back(chart.name + " is stretched " + stretch + " times");
      }
   }
   return problems;
}
