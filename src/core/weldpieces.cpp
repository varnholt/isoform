#include "core/weldpieces.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <glm/geometric.hpp>
#include <limits>
#include <numeric>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include "core/gridsurface.h"
#include "core/quadremesh.h"

namespace
{
using Loop = std::vector<uint32_t>;

/// \brief with RECIPE_LOG set, says on stderr why a join gave up; returns nothing for the caller to pass on.
std::nullopt_t giveUp(const char* why)
{
   if (std::getenv("RECIPE_LOG"))
   {
      std::fprintf(stderr, "  join gives up: %s\n", why);
   }
   return std::nullopt;
}

bool isInsideOrNear(const SolidField& field, glm::vec3 p, float margin)
{
   const auto sample = field.at(p);
   return sample && (sample->value < margin);
}

uint64_t edgeKey(uint32_t from, uint32_t to)
{
   return (static_cast<uint64_t>(from) << 32) | to;
}

size_t runtimeTriangleCount(const PolygonMesh& mesh)
{
   return std::ranges::fold_left(mesh.faces, size_t{0}, [](size_t sum, const PolygonFace& face) { return sum + (face.quad() ? 2 : 1); });
}

float medianEdgeLength(const PolygonMesh& mesh)
{
   std::vector<float> lengths;
   for (const auto& face : mesh.faces)
   {
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         lengths.push_back(glm::distance(mesh.positions[face.corners[k]], mesh.positions[face.corners[(k + 1) % n]]));
      }
   }
   if (lengths.empty())
   {
      return 0.f;
   }
   std::ranges::nth_element(lengths, lengths.begin() + lengths.size() / 2);
   return lengths[lengths.size() / 2];
}

struct Box
{
   glm::vec3 min{std::numeric_limits<float>::max()}, max{std::numeric_limits<float>::lowest()};
};

Box bounds(const PolygonMesh& mesh)
{
   Box box;
   for (const auto& p : mesh.positions)
   {
      box.min = glm::min(box.min, p);
      box.max = glm::max(box.max, p);
   }
   return box;
}

bool overlaps(const Box& a, const Box& b, float margin)
{
   return glm::all(glm::lessThanEqual(a.min - margin, b.max)) && glm::all(glm::lessThanEqual(b.min - margin, a.max));
}

/// \brief the median length of the mesh's edges with a corner inside `box` grown by `margin`; the median of all its
/// edges if none lies there.
float medianEdgeLengthNear(const PolygonMesh& mesh, const Box& box, float margin)
{
   std::vector<float> lengths;
   const auto inside = [&](glm::vec3 p)
   { return glm::all(glm::greaterThanEqual(p, box.min - margin)) && glm::all(glm::lessThanEqual(p, box.max + margin)); };
   for (const auto& face : mesh.faces)
   {
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         const auto p = mesh.positions[face.corners[k]], q = mesh.positions[face.corners[(k + 1) % n]];
         if (inside(p) || inside(q))
         {
            lengths.push_back(glm::distance(p, q));
         }
      }
   }
   if (lengths.empty())
   {
      return medianEdgeLength(mesh);
   }
   std::ranges::nth_element(lengths, lengths.begin() + lengths.size() / 2);
   return lengths[lengths.size() / 2];
}

/// \brief the volume inside both pieces, counted on the sample grid of `small`, or on cells a quarter of its quads
/// wide (at most 64 along each side) over its bounds where its field is exact.
double sharedVolume(const WeldPiece& small, const WeldPiece& other)
{
   double shared = 0.0;
   for (const auto* field : small.field.grids())
   {
      const double cell = static_cast<double>(field->cell_size) * field->cell_size * field->cell_size;
      for (int z = 0; z < field->size.z; ++z)
      {
         for (int y = 0; y < field->size.y; ++y)
         {
            for (int x = 0; x < field->size.x; ++x)
            {
               const glm::vec3 p = field->origin + glm::vec3(x, y, z) * field->cell_size;
               if ((field->at(x, y, z) < 0.f) && isInsideOrNear(other.field, p, 0.f))
               {
                  shared += cell;
               }
            }
         }
      }
   }
   if (!small.field.grids().empty())
   {
      return shared;
   }
   const auto box = bounds(small.mesh);
   // Cells a quarter of the quads wide, but at most 64 along each side, so the count stays quick for a piece cut
   // into tiny quads and still sees a thin one.
   const float wanted = 0.25f * medianEdgeLength(small.mesh);
   if (!(wanted > 0.f))
   {
      return 0.0;
   }
   const glm::vec3 size = box.max - box.min;
   const glm::ivec3 cells = glm::clamp(glm::ivec3(glm::ceil(size / wanted)), glm::ivec3(1), glm::ivec3(64));
   const glm::vec3 step = size / glm::vec3(cells);
   const double cell = static_cast<double>(step.x) * step.y * step.z;
   for (int z = 0; z < cells.z; ++z)
   {
      for (int y = 0; y < cells.y; ++y)
      {
         for (int x = 0; x < cells.x; ++x)
         {
            const glm::vec3 p = box.min + (glm::vec3(x, y, z) + 0.5f) * step;
            if (isInsideOrNear(small.field, p, 0.f) && isInsideOrNear(other.field, p, 0.f))
            {
               shared += cell;
            }
         }
      }
   }
   return shared;
}

/// \brief returns the openings of a mesh as loops in the direction its faces run along them, or nothing if a
/// corner sits on two openings.
std::optional<std::vector<Loop>> openings(const std::vector<PolygonFace>& faces)
{
   std::unordered_set<uint64_t> edges;
   for (const auto& face : faces)
   {
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         edges.insert(edgeKey(face.corners[k], face.corners[(k + 1) % n]));
      }
   }
   // The loops come in the order of the faces, not in that of a hash table, which differs between platforms.
   std::unordered_map<uint32_t, uint32_t> next;
   std::vector<uint32_t> starts;
   for (const auto& face : faces)
   {
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         const auto from = face.corners[k], to = face.corners[(k + 1) % n];
         if (edges.contains(edgeKey(to, from)))
         {
            continue;
         }
         if (!next.emplace(from, to).second)
         {
            return std::nullopt;
         }
         starts.push_back(from);
      }
   }
   std::vector<Loop> loops;
   for (const auto start : starts)
   {
      if (!next.contains(start))
      {
         continue;  // on a loop that is done
      }
      Loop loop{start};
      for (;;)
      {
         const auto found = next.find(loop.back());
         if (found == next.end())
         {
            return std::nullopt;  // an opening that does not close
         }
         const auto to = found->second;
         next.erase(found);
         if (to == loop.front())
         {
            break;
         }
         loop.push_back(to);
      }
      loops.push_back(std::move(loop));
   }
   return loops;
}

glm::vec3 centroid(const std::vector<glm::vec3>& positions, const Loop& loop)
{
   glm::vec3 sum(0.f);
   for (const auto v : loop)
   {
      sum += positions[v];
   }
   return sum / static_cast<float>(loop.size());
}

/// \brief turns both loops so they start where they come closest to each other: what joins them then depends on their
/// shape, not on where the loops happened to start.
void startWhereClosest(const std::vector<glm::vec3>& positions, Loop& a, Loop& b)
{
   float closest = std::numeric_limits<float>::max();
   size_t a_start = 0, b_start = 0;
   for (size_t i = 0; i < a.size(); ++i)
   {
      for (size_t j = 0; j < b.size(); ++j)
      {
         if (const float apart = glm::distance(positions[a[i]], positions[b[j]]); apart < closest)
         {
            closest = apart;
            a_start = i;
            b_start = j;
         }
      }
   }
   std::ranges::rotate(a, a.begin() + static_cast<std::ptrdiff_t>(a_start));
   std::ranges::rotate(b, b.begin() + static_cast<std::ptrdiff_t>(b_start));
}

/// \brief the share of the loop's length up to each corner, ending with 1 for the way back to the start.
std::vector<float> lengthShares(const std::vector<glm::vec3>& positions, const Loop& loop)
{
   std::vector<float> shares{0.f};
   for (size_t i = 0; i < loop.size(); ++i)
   {
      shares.push_back(shares.back() + glm::distance(positions[loop[i]], positions[loop[(i + 1) % loop.size()]]));
   }
   for (auto& share : shares)
   {
      share /= std::max(shares.back(), 1e-12f);
   }
   return shares;
}

/// \brief Newton steps on both distances at once, each the shortest move that brings both to zero as far as their
/// directions tell. Fast and exact where the surfaces cross at a shallow angle; fails where they run side by side.
std::optional<glm::vec3> newtonOntoCrossing(const WeldPiece& a, const WeldPiece& b, glm::vec3 start, float tolerance)
{
   constexpr int steps = 16;
   glm::vec3 p = start;
   for (int step = 0; step < steps; ++step)
   {
      const auto da = a.field.at(p), db = b.field.at(p);
      if (!da || !db)
      {
         return std::nullopt;
      }
      if ((std::abs(da->value) < 1e-4f * tolerance) && (std::abs(db->value) < 1e-4f * tolerance))
      {
         break;
      }
      const auto ga = da->gradient, gb = db->gradient;
      const float aa = glm::dot(ga, ga), ab = glm::dot(ga, gb), bb = glm::dot(gb, gb);
      const float det = aa * bb - ab * ab;
      if (det < 1e-3f * aa * bb)
      {
         return std::nullopt;  // the surfaces run side by side here: no clear crossing
      }
      const float la = (bb * da->value - ab * db->value) / det, lb = (aa * db->value - ab * da->value) / det;
      p -= la * ga + lb * gb;
   }
   const auto da = a.field.at(p), db = b.field.at(p);
   if (!da || !db || (std::abs(da->value) > tolerance) || (std::abs(db->value) > tolerance))
   {
      return std::nullopt;
   }
   return p;
}

/// \brief stepping onto each surface in turn: slow at shallow angles but steady from farther away.
std::optional<glm::vec3> alternatingOntoCrossing(const WeldPiece& a, const WeldPiece& b, glm::vec3 start, float tolerance)
{
   constexpr int rounds = 12;
   glm::vec3 p = start;
   for (int round = 0; round < rounds; ++round)
   {
      for (const auto* piece : {&a, &b})
      {
         const auto s = piece->field.at(p);
         const float steepness = s ? glm::dot(s->gradient, s->gradient) : 0.f;
         if (steepness < 0.0625f)
         {
            return std::nullopt;
         }
         p -= s->gradient * (s->value / steepness);
      }
   }
   const auto da = a.field.at(p), db = b.field.at(p);
   if (!da || !db || (std::abs(da->value) > tolerance) || (std::abs(db->value) > tolerance))
   {
      return std::nullopt;
   }
   return p;
}

/// \brief moves a point onto the line where both surfaces cross.
std::optional<glm::vec3> ontoCrossing(const WeldPiece& a, const WeldPiece& b, glm::vec3 start, float tolerance)
{
   if (const auto p = alternatingOntoCrossing(a, b, start, tolerance))
   {
      return p;
   }
   const auto near = alternatingOntoCrossing(a, b, start, std::numeric_limits<float>::max());
   return newtonOntoCrossing(a, b, near.value_or(start), tolerance);
}

glm::vec3 faceNormal(const std::vector<glm::vec3>& positions, const PolygonFace& face)
{
   const auto& c = face.corners;
   return glm::cross(positions[c[2]] - positions[c[0]], positions[c[3]] - positions[c[1]]) +
          (face.quad() ? glm::vec3(0.f) : glm::cross(positions[c[1]] - positions[c[0]], positions[c[2]] - positions[c[0]]));
}

glm::vec3 faceCentre(const std::vector<glm::vec3>& positions, const PolygonFace& face)
{
   glm::vec3 sum(0.f);
   for (int k = 0; k < face.cornerCount(); ++k)
   {
      sum += positions[face.corners[k]];
   }
   return sum / static_cast<float>(face.cornerCount());
}

/// \brief where the rows bridging two openings run, and which surface each row must face along.
struct Rows
{
   /// \brief how many lines of new corners run around between the openings; one row more than this is filled.
   size_t lines = 1;
   /// \brief the corner of `line` between a corner of opening a and the matching corner of opening b, or nothing
   /// if no good corner is found there.
   std::function<std::optional<glm::vec3>(glm::vec3 a_corner, glm::vec3 b_corner, size_t line)> place;
   const SolidField* a_side = nullptr;  //!< the row touching opening a faces along this
   const SolidField* middle = nullptr;  //!< the rows between two new lines
   const SolidField* b_side = nullptr;  //!< the row touching opening b
};

/// \brief true if the face looks the way the surface it lies on faces.
/// The direction is read at the corners, which lie on the surface: the middle of a face bent round a thin part can
/// lie deep inside it, where a sampled field hardly knows which way is out. A tie is settled at the middle.
bool facesOutward(const std::vector<glm::vec3>& positions, const PolygonFace& face, const SolidField& surface)
{
   const auto normal = faceNormal(positions, face);
   const float area = glm::length(normal);
   int votes = 0;
   for (int k = 0; k < face.cornerCount(); ++k)
   {
      // A corner on an edge of the surface, its direction across the face, abstains.
      const auto s = surface.at(positions[face.corners[k]]);
      const float along = s ? glm::dot(normal, s->gradient) / std::max(area * glm::length(s->gradient), 1e-12f) : 0.f;
      votes += (along > 0.25f) ? 1 : (along < -0.25f) ? -1 : 0;
   }
   if (votes != 0)
   {
      return votes > 0;
   }
   const auto s = surface.at(faceCentre(positions, face));
   return s && (glm::dot(normal, s->gradient) > 0.f);
}

/// \brief moves a point a few steps down the slope of `field` until the distance is `level`; the point as it was if
/// the field is too flat there.
glm::vec3 pulledOnto(const SolidField& field, glm::vec3 p, float level = 0.f)
{
   auto target = p;
   for (int step = 0; step < 4; ++step)
   {
      const auto sample = field.at(target);
      const float steepness = sample ? glm::dot(sample->gradient, sample->gradient) : 0.f;
      if (steepness < 0.0625f)
      {
         return p;
      }
      target -= sample->gradient * ((sample->value - level) / steepness);
   }
   return target;
}

/// \brief a new corner mixed from existing corners (`weights` summing to one) and pulled onto `field`, to the
/// distance the field gives the corners it comes from: a sampled field is off by a little along the edges of a
/// solid, and a corner between two corners on such an edge stays on the edge with them.
glm::vec3
mixedOnto(const SolidField& field, const std::vector<glm::vec3>& positions, std::initializer_list<std::pair<uint32_t, float>> weights)
{
   glm::vec3 p(0.f);
   float level = 0.f;
   for (const auto [corner, weight] : weights)
   {
      p += weight * positions[corner];
      const auto s = field.at(positions[corner]);
      level += weight * (s ? s->value : 0.f);
   }
   return pulledOnto(field, p, level);
}

/// \brief how an edge of an opening is split to give it more corners.
enum class EdgeSplit : uint8_t
{
   None,
   Third,  //!< cut in three, its face cut into four quads
   Odd     //!< left whole against two edges of the other opening: one triangle in the bridge
};

/// \brief the points of a loop moved and stretched along each axis to fill the box from -1 to 1, so two openings of
/// different size and shape compare by where around their loops their corners lie. An axis the loop hardly spans
/// is stretched only as much as a tenth of its longest.
std::vector<glm::vec3> normalized(std::vector<glm::vec3> points)
{
   glm::vec3 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
   for (const auto& q : points)
   {
      low = glm::min(low, q);
      high = glm::max(high, q);
   }
   const auto half = 0.5f * (high - low);
   const auto extent = glm::max(half, glm::vec3(0.1f * std::max({half.x, half.y, half.z, 1e-6f})));
   for (auto& q : points)
   {
      q = (q - 0.5f * (low + high)) / extent;
   }
   return points;
}

/// \brief how to split the edges of the opening through the points `coarse` so its corners pair up one to one with
/// those of the opening through `fine` (both running the same way round), the pairs lying as close as they can: a
/// walk along both loops at once, each step one edge of `coarse` against one edge of `fine`, or against three if
/// the edge is `cuttable` in three. If the difference is odd one step takes two edges of `fine` against one whole
/// edge, which leaves a triangle. Returns the summed distance of the pairs with the splits, or nothing to split and
/// no distance if no such walk exists.
std::pair<float, std::vector<EdgeSplit>>
planSplits(const std::vector<glm::vec3>& coarse_points, const std::vector<glm::vec3>& fine_points, const std::vector<bool>& cuttable)
{
   const auto coarse = normalized(coarse_points), fine = normalized(fine_points);
   const size_t n = coarse.size(), m = fine.size();
   constexpr float none = std::numeric_limits<float>::max();
   std::vector<EdgeSplit> plan(n, EdgeSplit::None);
   if ((n < 3) || (m < n) || (m > 3 * n))
   {
      return {none, plan};
   }
   const auto c = [&](size_t i, float t) { return glm::mix(coarse[i % n], coarse[(i + 1) % n], t); };
   const auto nearest = std::ranges::min_element(fine, {}, [&](glm::vec3 q) { return glm::distance(q, coarse[0]); });
   const auto first = static_cast<size_t>(nearest - fine.begin());
   float median = 0.f;
   {
      std::vector<float> lengths;
      for (size_t i = 0; i < n; ++i)
      {
         lengths.push_back(glm::distance(c(i, 0.f), c(i, 1.f)));
      }
      std::ranges::nth_element(lengths, lengths.begin() + n / 2);
      median = lengths[n / 2];
   }
   const float odd_step_cost = 4.f * median;
   float best_total = none;
   for (const int shift : {-2, -1, 0, 1, 2})
   {
      const auto f = [&](size_t j) { return fine[(first + 2 * m + static_cast<size_t>(shift) + j) % m]; };
      std::vector<float> cost((n + 1) * (m + 1), none);
      std::vector<EdgeSplit> how((n + 1) * (m + 1), EdgeSplit::None);
      const auto at = [&](size_t i, size_t j) { return i * (m + 1) + j; };
      cost[at(0, 0)] = 0.f;
      for (size_t i = 0; i < n; ++i)
      {
         for (size_t j = 0; j <= m; ++j)
         {
            const float here = cost[at(i, j)];
            if (here == none)
            {
               continue;
            }
            const auto relax = [&](size_t j2, float add, EdgeSplit step)
            {
               if ((j2 <= m) && (here + add < cost[at(i + 1, j2)]))
               {
                  cost[at(i + 1, j2)] = here + add;
                  how[at(i + 1, j2)] = step;
               }
            };
            relax(j + 1, glm::distance(c(i, 1.f), f(j + 1)), EdgeSplit::None);
            if (cuttable[i])
            {
               relax(
                  j + 3,
                  glm::distance(c(i, 1.f / 3.f), f(j + 1)) + glm::distance(c(i, 2.f / 3.f), f(j + 2)) + glm::distance(c(i, 1.f), f(j + 3)),
                  EdgeSplit::Third
               );
            }
            if ((m - n) % 2 == 1)
            {
               relax(j + 2, odd_step_cost + glm::distance(c(i, 1.f), f(j + 2)), EdgeSplit::Odd);
            }
         }
      }
      if (cost[at(n, m)] >= best_total)
      {
         continue;
      }
      best_total = cost[at(n, m)];
      for (size_t i = n, j = m; i > 0; --i)
      {
         plan[i - 1] = how[at(i, j)];
         j -= (plan[i - 1] == EdgeSplit::None) ? 1 : (plan[i - 1] == EdgeSplit::Third) ? 3 : 2;
      }
   }
   return {best_total, plan};
}

/// \brief the quads facing along each directed edge.
std::unordered_map<uint64_t, size_t> quadsByEdge(const PolygonMesh& mesh)
{
   std::unordered_map<uint64_t, size_t> face_of;
   for (size_t f = 0; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      if (face.quad())
      {
         for (int k = 0; k < 4; ++k)
         {
            face_of.emplace(edgeKey(face.corners[k], face.corners[(k + 1) % 4]), f);
         }
      }
   }
   return face_of;
}

/// \brief the ring of quads behind edge `i` of the opening: each entered by one edge and left by the opposite one,
/// as (face, corner where the entry edge starts). `exit` is the edge of the opening the ring comes out at. Nothing
/// if the ring meets a triangle, runs into itself or comes out at another opening.
std::optional<std::vector<std::pair<size_t, int>>>
ringBehind(const PolygonMesh& mesh, const std::unordered_map<uint64_t, size_t>& face_of, const Loop& loop, size_t i, size_t& exit)
{
   std::vector<std::pair<size_t, int>> ring;
   std::unordered_set<size_t> seen;
   auto u = loop[i], v = loop[(i + 1) % loop.size()];
   for (;;)
   {
      const auto found = face_of.find(edgeKey(u, v));
      if ((found == face_of.end()) || !seen.insert(found->second).second)
      {
         return std::nullopt;
      }
      const auto& face = mesh.faces[found->second];
      int k = 0;
      while (face.corners[k] != u)
      {
         ++k;
      }
      ring.emplace_back(found->second, k);
      const auto w = face.corners[(k + 2) % 4], x = face.corners[(k + 3) % 4];
      if (!face_of.contains(edgeKey(x, w)) && !std::ranges::any_of(
                                                 mesh.faces,
                                                 [&](const PolygonFace& g)
                                                 {
                                                    for (int q = 0; q < g.cornerCount(); ++q)
                                                    {
                                                       if ((g.corners[q] == x) && (g.corners[(q + 1) % g.cornerCount()] == w))
                                                       {
                                                          return true;
                                                       }
                                                    }
                                                    return false;
                                                 }
                                              ))
      {
         for (size_t j = 0; j < loop.size(); ++j)
         {
            if ((loop[j] == w) && (loop[(j + 1) % loop.size()] == x) && (j != i))
            {
               exit = j;
               return ring;
            }
         }
         return std::nullopt;
      }
      u = x;
      v = w;
   }
}

/// \brief gives the opening `loop` (running the way its faces run) as many corners as the opening `other` (running
/// the same way round) while its faces stay quads. An edge is cut in three and its quad A B C D (A B on the opening)
/// becomes four: two side by side along the opening, one at each end reaching across to C and D, one along C D. Or
/// two edges of the opening joined by a ring of quads are both cut in half, with every quad of the ring. The edges
/// are chosen so the corners of both openings pair up closest. New corners are pulled onto `field`.
void addCornersToOpening(PolygonMesh& mesh, Loop& loop, const Loop& other, const SolidField& field)
{
   if (other.size() <= loop.size())
   {
      return;
   }
   // First rings of quads from one edge of the opening to another, both edges and every quad cut in half: one
   // corner more at each end. Greedily the ring that lets the corners pair up closest, while that gets closer.
   auto face_of = quadsByEdge(mesh);
   std::vector<size_t> partner(loop.size(), loop.size());
   std::vector<std::vector<std::pair<size_t, int>>> rings(loop.size());
   for (size_t i = 0; i < loop.size(); ++i)
   {
      size_t exit = loop.size();
      if (auto ring = ringBehind(mesh, face_of, loop, i, exit))
      {
         partner[i] = exit;
         rings[i] = std::move(*ring);
      }
   }
   std::vector<glm::vec3> fine;
   for (const auto v : other)
   {
      fine.push_back(mesh.positions[v]);
   }
   std::vector<bool> halved(loop.size(), false);
   const auto costWith = [&](const std::vector<bool>& halves)
   {
      std::vector<glm::vec3> points;
      std::vector<bool> cuttable;
      for (size_t i = 0; i < loop.size(); ++i)
      {
         const auto p = mesh.positions[loop[i]], q = mesh.positions[loop[(i + 1) % loop.size()]];
         const bool quad = face_of.contains(edgeKey(loop[i], loop[(i + 1) % loop.size()]));
         points.push_back(p);
         cuttable.push_back(quad);
         if (halves[i])
         {
            points.push_back(0.5f * (p + q));
            cuttable.push_back(true);
         }
      }
      return planSplits(points, fine, cuttable).first;
   };
   std::unordered_set<size_t> ringed_faces;
   float current = costWith(halved);
   for (size_t added = loop.size(); added + 2 <= other.size(); added += 2)
   {
      size_t best = loop.size();
      float best_cost = current;
      for (size_t i = 0; i < loop.size(); ++i)
      {
         const auto j = partner[i];
         if ((j >= loop.size()) || (j < i) || halved[i] || halved[j] ||
             std::ranges::any_of(rings[i], [&](const auto& entry) { return ringed_faces.contains(entry.first); }))
         {
            continue;
         }
         halved[i] = halved[j] = true;
         const float with = costWith(halved);
         halved[i] = halved[j] = false;
         if (with < best_cost)
         {
            best_cost = with;
            best = i;
         }
      }
      if (best == loop.size())
      {
         break;
      }
      halved[best] = halved[partner[best]] = true;
      for (const auto& entry : rings[best])
      {
         ringed_faces.insert(entry.first);
      }
      current = best_cost;
   }
   std::unordered_map<uint64_t, uint32_t> middle_of;
   const auto middle = [&](uint32_t p, uint32_t q)
   {
      const auto key = edgeKey(std::min(p, q), std::max(p, q));
      const auto [it, added] = middle_of.try_emplace(key, static_cast<uint32_t>(mesh.positions.size()));
      if (added)
      {
         mesh.positions.push_back(mixedOnto(field, mesh.positions, {{p, 0.5f}, {q, 0.5f}}));
      }
      return it->second;
   };
   std::vector<std::vector<uint32_t>> inserted(loop.size());
   for (size_t i = 0; i < loop.size(); ++i)
   {
      const auto j = partner[i];
      if (!halved[i] || (j < i))
      {
         continue;
      }
      for (const auto [f, k] : rings[i])
      {
         const auto c = mesh.faces[f].corners;
         const auto u = c[k], v = c[(k + 1) % 4], w = c[(k + 2) % 4], x = c[(k + 3) % 4];
         const auto m0 = middle(u, v), m1 = middle(w, x);
         mesh.faces[f] = PolygonFace{{u, m0, m1, x}};
         mesh.faces.push_back(PolygonFace{{m0, v, w, m1}});
      }
      inserted[i] = {middle(loop[i], loop[(i + 1) % loop.size()])};
      inserted[j] = {middle(loop[j], loop[(j + 1) % loop.size()])};
   }
   const auto lengthen = [&]()
   {
      Loop longer;
      for (size_t i = 0; i < loop.size(); ++i)
      {
         longer.push_back(loop[i]);
         longer.insert(longer.end(), inserted[i].begin(), inserted[i].end());
      }
      loop = std::move(longer);
   };
   lengthen();

   // Then the cuts in three, planned again on the lengthened opening.
   face_of = quadsByEdge(mesh);
   std::vector<bool> cuttable(loop.size(), false);
   for (size_t i = 0; i < loop.size(); ++i)
   {
      cuttable[i] = face_of.contains(edgeKey(loop[i], loop[(i + 1) % loop.size()]));
   }
   std::vector<glm::vec3> points;
   for (const auto v : loop)
   {
      points.push_back(mesh.positions[v]);
   }
   const auto cut = planSplits(points, fine, cuttable).second;
   inserted.assign(loop.size(), {});
   std::unordered_set<size_t> cut_faces;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      if (cut[i] != EdgeSplit::Third)
      {
         continue;
      }
      const auto u = loop[i], v = loop[(i + 1) % loop.size()];
      const auto found = face_of.find(edgeKey(u, v));
      if ((found == face_of.end()) || !cut_faces.insert(found->second).second)
      {
         continue;
      }
      auto& face = mesh.faces[found->second];
      int k = 0;
      while (face.corners[k] != u)
      {
         ++k;
      }
      const auto a = face.corners[k], b = face.corners[(k + 1) % 4], c = face.corners[(k + 2) % 4], d = face.corners[(k + 3) % 4];
      const auto at = [&](float along, float across)
      {
         return mixedOnto(
            field,
            mesh.positions,
            {{a, (1.f - along) * (1.f - across)}, {b, along * (1.f - across)}, {c, along * across}, {d, (1.f - along) * across}}
         );
      };
      const std::array<glm::vec3, 4> placed{at(1.f / 3.f, 0.f), at(2.f / 3.f, 0.f), at(1.f / 3.f, 0.5f), at(2.f / 3.f, 0.5f)};
      const auto m1 = static_cast<uint32_t>(mesh.positions.size());
      mesh.positions.insert(mesh.positions.end(), placed.begin(), placed.end());
      const uint32_t m2 = m1 + 1, p1 = m1 + 2, p2 = m1 + 3;
      const std::array<PolygonFace, 4> split{
         PolygonFace{{a, m1, p1, d}}, PolygonFace{{m1, m2, p2, p1}}, PolygonFace{{m2, b, c, p2}}, PolygonFace{{p1, p2, c, d}}
      };
      const auto& positions = mesh.positions;
      if (!std::ranges::all_of(split, [&](const PolygonFace& f) { return isWellShaped(positions, f); }))
      {
         mesh.positions.resize(m1);
         cut_faces.erase(found->second);
         continue;
      }
      face = split[0];
      mesh.faces.insert(mesh.faces.end(), split.begin() + 1, split.end());
      inserted[i] = {m1, m2};
   }
   lengthen();
}

/// \brief cuts edge `edge` of the opening `loop` (running the way its faces run) at `t` from its first corner, with
/// every quad of the ring behind it, so the opening gets a corner there and one where the ring comes out again.
/// Returns the new corner on the edge; new corners lie on `own`. Nothing, and nothing cut, if the ring meets a
/// triangle, runs into itself or comes out at another opening.
std::optional<uint32_t> cutRing(PolygonMesh& mesh, Loop& loop, size_t edge, float t, const SolidField& own)
{
   size_t exit = loop.size();
   const auto ring = ringBehind(mesh, quadsByEdge(mesh), loop, edge, exit);
   if (!ring)
   {
      return std::nullopt;
   }
   // Each quad of the ring is entered along a b and left along w x: both cut at t from a and from x.
   std::unordered_map<uint64_t, uint32_t> cut_of;
   const auto cut = [&](uint32_t p, uint32_t q)
   {
      const auto [it, added] = cut_of.try_emplace(edgeKey(p, q), static_cast<uint32_t>(mesh.positions.size()));
      if (added)
      {
         mesh.positions.push_back(mixedOnto(own, mesh.positions, {{p, 1.f - t}, {q, t}}));
      }
      return it->second;
   };
   uint32_t exit_cut = 0;
   for (const auto [f, k] : *ring)
   {
      const auto c = mesh.faces[f].corners;
      const auto a = c[k], b = c[(k + 1) % 4], w = c[(k + 2) % 4], x = c[(k + 3) % 4];
      const auto m0 = cut(a, b), m1 = cut(x, w);
      mesh.faces[f] = PolygonFace{{a, m0, m1, x}};
      mesh.faces.push_back(PolygonFace{{m0, b, w, m1}});
      exit_cut = m1;
   }
   const auto entry_cut = cut(loop[edge], loop[(edge + 1) % loop.size()]);
   Loop longer;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      longer.push_back(loop[i]);
      if (i == edge)
      {
         longer.push_back(entry_cut);
      }
      if (i == exit)
      {
         longer.push_back(exit_cut);
      }
   }
   loop = std::move(longer);
   return entry_cut;
}

/// \brief gives the opening `loop` (running the way its faces run) a corner wherever the surface of `other` it runs
/// along flush ends on one of its edges: there an upright crease between the pieces reaches the flush surface, and
/// the crease needs a corner to end on. A corner of the opening close by moves onto that point; else the edge is cut
/// there together with the ring of quads behind it, keeping every face a quad. New corners lie on `own`.
void addCreaseEnds(PolygonMesh& mesh, Loop& loop, const SolidField& other, const SolidField& own, float fine)
{
   const float on = 0.02f * fine;
   std::vector<glm::vec3> ends;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      auto from = mesh.positions[loop[i]], to = mesh.positions[loop[(i + 1) % loop.size()]];
      auto s_from = other.at(from), s_to = other.at(to);
      if (!s_from || !s_to)
      {
         continue;
      }
      if (std::abs(s_to->value) < on)
      {
         std::swap(from, to);
         std::swap(s_from, s_to);
      }
      const auto along = to - from;
      const float length = glm::length(along);
      if ((std::abs(s_from->value) >= on) || (s_to->value <= on) || (length <= 0.f) ||
          (std::abs(glm::dot(along, s_from->gradient)) > 0.3f * length * glm::length(s_from->gradient)))
      {
         continue;  // not running along the other surface out past its end
      }
      float low = 0.f, high = 1.f;
      for (int step = 0; step < 24; ++step)
      {
         const float middle = 0.5f * (low + high);
         const auto s = other.at(glm::mix(from, to, middle));
         ((s && (s->value < 0.5f * on)) ? low : high) = middle;
      }
      ends.push_back(glm::mix(from, to, low));
   }
   for (const auto end : ends)
   {
      size_t edge = loop.size();
      float t = 0.f, nearest = std::numeric_limits<float>::max();
      for (size_t i = 0; i < loop.size(); ++i)
      {
         const auto from = mesh.positions[loop[i]], to = mesh.positions[loop[(i + 1) % loop.size()]];
         const float length2 = glm::dot(to - from, to - from);
         const float along = std::clamp(glm::dot(end - from, to - from) / std::max(length2, 1e-12f), 0.f, 1.f);
         const float distance = glm::distance(from + along * (to - from), end);
         if (distance < nearest)
         {
            nearest = distance;
            edge = i;
            t = along;
         }
      }
      if ((edge == loop.size()) || (nearest > 0.05f * fine))
      {
         continue;
      }
      const auto u = loop[edge], v = loop[(edge + 1) % loop.size()];
      const float length = glm::distance(mesh.positions[u], mesh.positions[v]);
      if ((std::min(t, 1.f - t) * length < 0.05f * fine))
      {
         continue;  // a corner is already there
      }
      // A corner close by moves onto the end along its straight edge, unless a face around it would lose its shape.
      const auto moveOnto = [&](uint32_t corner)
      {
         const auto original = mesh.positions[corner];
         mesh.positions[corner] = end;
         for (const auto& face : mesh.faces)
         {
            if (std::ranges::find(face.corners, corner) != face.corners.end() && !isWellShaped(mesh.positions, face))
            {
               mesh.positions[corner] = original;
               return false;
            }
         }
         return true;
      };
      if (((t < 0.2f) && moveOnto(u)) || ((t > 0.8f) && moveOnto(v)))
      {
         continue;
      }
      if (const auto corner = cutRing(mesh, loop, edge, t, own))
      {
         mesh.positions[*corner] = end;
      }
      else
      {
         (t < 0.5f) ? moveOnto(u) : moveOnto(v);
      }
   }
}

/// \brief where a flush surface ends at a crease, the crossing line meets an opening on one of its edges: the corner
/// placed there would fold the row beside it. Such a corner takes the place of the neighbouring corner of that
/// opening, which moves onto it along the edge (a straight crease, so its faces stay flat), unless a face would lose
/// its shape.
void snapOntoOpenings(
   PolygonMesh& mesh,
   const Loop& a_loop,
   const Loop& b_loop,
   const std::vector<std::pair<size_t, size_t>>& stations,
   const std::vector<size_t>& line_station,
   std::vector<uint32_t>& line
)
{
   std::unordered_map<uint32_t, std::vector<size_t>> faces_of;
   for (size_t f = 0; f < mesh.faces.size(); ++f)
   {
      for (int k = 0; k < mesh.faces[f].cornerCount(); ++k)
      {
         faces_of[mesh.faces[f].corners[k]].push_back(f);
      }
   }
   std::unordered_set<uint32_t> taken;
   for (size_t l = 0; l < line_station.size(); ++l)
   {
      const auto [i, j] = stations[line_station[l]];
      const auto p = mesh.positions[line[l]];
      for (const auto* loop : {&a_loop, &b_loop})
      {
         const auto own_index = (loop == &a_loop) ? i : j;
         const auto own = (*loop)[own_index % loop->size()];
         bool snapped = false;
         for (const size_t step : {size_t{1}, loop->size() - 1})
         {
            const auto other = (*loop)[(own_index + step) % loop->size()];
            const auto from = mesh.positions[own], to = mesh.positions[other];
            const float length = glm::distance(from, to);
            const float t = glm::dot(p - from, to - from) / std::max(length * length, 1e-12f);
            if ((t < 0.25f) || (t > 1.05f) || (glm::distance(from + t * (to - from), p) > 0.05f * length) || taken.contains(other))
            {
               continue;
            }
            const auto original = mesh.positions[other];
            mesh.positions[other] = p;
            if (!std::ranges::all_of(faces_of[other], [&](size_t f) { return isWellShaped(mesh.positions, mesh.faces[f]); }))
            {
               mesh.positions[other] = original;
               continue;
            }
            taken.insert(other);
            line[l] = other;
            // The station that pairs that corner across has its corner halfway along the flat shared surface, in
            // line with it: it collapses onto the corner too, leaving a triangle on each side.
            for (size_t l2 = 0; l2 < line_station.size(); ++l2)
            {
               const auto [i2, j2] = stations[line_station[l2]];
               if ((l2 != l) && ((*loop)[((loop == &a_loop) ? i2 : j2) % loop->size()] == other))
               {
                  line[l2] = other;
               }
            }
            snapped = true;
            break;
         }
         if (snapped)
         {
            break;
         }
      }
   }
}

/// \brief bridges an opening of piece a with one of piece b by rows of faces running around between them.
/// `a_loop` runs the way a's faces run along it; `b_loop` the other way round, so both go the same way around.
bool bridge(PolygonMesh& mesh, const Loop& a_loop, Loop b_loop, const Rows& rows)
{
   const auto n = a_loop.size(), m = b_loop.size();
   if ((n < 3) || (m < 3))
   {
      giveUp("an opening with fewer than three corners");
      return false;
   }
   const auto& p = mesh.positions;
   const auto nearest = std::ranges::min_element(b_loop, {}, [&](uint32_t v) { return glm::distance(p[v], p[a_loop[0]]); });
   std::ranges::rotate(b_loop, nearest);
   const auto a_shares = lengthShares(p, a_loop), b_shares = lengthShares(p, b_loop);
   std::vector<std::pair<size_t, size_t>> stations{{0, 0}};
   if (n == m)
   {
      // As many corners on both: pair them one to one, turned so the pairs lie closest, and every row is quads.
      size_t best_turn = 0;
      float best = std::numeric_limits<float>::max();
      const auto points = [&](const Loop& loop)
      {
         std::vector<glm::vec3> points;
         for (const auto v : loop)
         {
            points.push_back(p[v]);
         }
         return normalized(std::move(points));
      };
      const auto a_points = points(a_loop), b_points = points(b_loop);
      for (size_t turn = 0; turn < m; ++turn)
      {
         float sum = 0.f;
         for (size_t i = 0; i < n; ++i)
         {
            sum += glm::distance(a_points[i], b_points[(i + turn) % m]);
         }
         if (sum < best)
         {
            best = sum;
            best_turn = turn;
         }
      }
      std::ranges::rotate(b_loop, b_loop.begin() + static_cast<std::ptrdiff_t>(best_turn));
      for (size_t i = 1; i < n; ++i)
      {
         stations.emplace_back(i, i);
      }
   }

   // Otherwise walk both loops together, a step on one or both at a time, keeping their length shares level.
   for (size_t i = 0, j = 0; (n != m) && ((i < n) || (j < m));)
   {
      if (i == n)
      {
         ++j;
      }
      else if (j == m)
      {
         ++i;
      }
      else if (a_shares[i + 1] < b_shares[j + 1] - 0.5f * (b_shares[j + 1] - b_shares[j]))
      {
         ++i;
      }
      else if (b_shares[j + 1] < a_shares[i + 1] - 0.5f * (a_shares[i + 1] - a_shares[i]))
      {
         ++j;
      }
      else
      {
         ++i;
         ++j;
      }
      stations.emplace_back(i, j);
      if ((i == n) && (j == m))
      {
         stations.pop_back();  // the last station is the first
      }
   }

   // Each new line gets as many corners as the shorter opening, so the row on that side and the rows between new
   // lines are all quads; the row on the other side takes a triangle wherever its opening has a corner more.
   const bool a_is_coarse = n <= m;
   const auto advances = [&](size_t s, bool on_a_side)
   {
      const auto next = (s + 1) % stations.size();
      return on_a_side ? (stations[next].first != stations[s].first) : (stations[next].second != stations[s].second);
   };
   std::vector<size_t> line_of(stations.size());
   std::vector<size_t> line_station;
   for (size_t s = 0; s < stations.size(); ++s)
   {
      if ((s > 0) && !advances(s - 1, a_is_coarse))
      {
         line_of[s] = line_of[s - 1];
         continue;
      }
      line_of[s] = line_station.size();
      line_station.push_back(s);
   }
   std::vector<std::vector<uint32_t>> lines(rows.lines);
   for (size_t l = 0; l < rows.lines; ++l)
   {
      for (const auto s : line_station)
      {
         const auto [i, j] = stations[s];
         const auto corner = rows.place(mesh.positions[a_loop[i % n]], mesh.positions[b_loop[j % m]], l);
         if (!corner)
         {
            giveUp("no corner found between the openings");
            return false;
         }
         lines[l].push_back(static_cast<uint32_t>(mesh.positions.size()));
         mesh.positions.push_back(*corner);
      }
   }
   if (rows.lines == 1)
   {
      snapOntoOpenings(mesh, a_loop, b_loop, stations, line_station, lines.front());
   }
   const auto first_new = mesh.faces.size();
   std::vector<const SolidField*> surface_of;
   const auto add = [&](PolygonFace face, const SolidField* surface)
   {
      mesh.faces.push_back(face);
      surface_of.push_back(surface);
   };
   const auto count = line_station.size();
   for (size_t s = 0; s < stations.size(); ++s)
   {
      const auto [i, j] = stations[s];
      const auto [i2, j2] = stations[(s + 1) % stations.size()];
      const auto ai = a_loop[i % n], ai2 = a_loop[i2 % n], bj = b_loop[j % m], bj2 = b_loop[j2 % m];
      const auto here = line_of[s] % count, next = (advances(s, a_is_coarse) ? line_of[s] + 1 : line_of[s]) % count;
      auto ms = lines.front()[here], ms2 = lines.front()[next];
      const bool a_moves = ai2 != ai, b_moves = bj2 != bj, line_moves = ms2 != ms;
      if (a_moves && line_moves)
      {
         add({{ai2, ai, ms, ms2}}, rows.a_side);
      }
      else if (a_moves)
      {
         add({{ai2, ai, ms, ms}}, rows.a_side);
      }
      else if (line_moves)
      {
         add({{ai, ms, ms2, ms2}}, rows.a_side);
      }
      for (size_t l = 1; l < lines.size(); ++l)
      {
         if (line_moves)
         {
            add({{ms2, ms, lines[l][here], lines[l][next]}}, rows.middle);
         }
         ms = lines[l][here];
         ms2 = lines[l][next];
      }
      if (b_moves && line_moves)
      {
         add({{ms2, ms, bj, bj2}}, rows.b_side);
      }
      else if (b_moves)
      {
         add({{ms, bj, bj2, bj2}}, rows.b_side);
      }
      else if (line_moves)
      {
         add({{ms2, ms, bj, bj}}, rows.b_side);
      }
   }
   // A corner snapped onto an opening leaves a face folded onto itself (it cancels out: drop it) or a triangle.
   std::vector<PolygonFace> kept_faces;
   std::vector<const SolidField*> kept_surfaces;
   for (size_t f = first_new; f < mesh.faces.size(); ++f)
   {
      const auto c = mesh.faces[f].corners;
      if ((c[0] == c[2]) || (c[1] == c[3]))
      {
         continue;
      }
      std::vector<uint32_t> distinct;
      for (int k = 0; k < 4; ++k)
      {
         if (c[k] != c[(k + 3) % 4])
         {
            distinct.push_back(c[k]);
         }
      }
      if (distinct.size() < 3)
      {
         continue;
      }
      kept_faces.push_back(distinct.size() == 4 ? PolygonFace{c} : PolygonFace{{distinct[0], distinct[1], distinct[2], distinct[2]}});
      kept_surfaces.push_back(surface_of[f - first_new]);
   }
   mesh.faces.resize(first_new);
   mesh.faces.insert(mesh.faces.end(), kept_faces.begin(), kept_faces.end());
   surface_of = std::move(kept_surfaces);
   for (size_t f = first_new; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      if (!isWellShaped(mesh.positions, face) || !facesOutward(mesh.positions, face, *surface_of[f - first_new]))
      {
         giveUp(!isWellShaped(mesh.positions, face) ? "badly shaped bridge face" : "bridge face turned over");
         return false;
      }
   }
   return true;
}

/// \brief a corner of opening a paired with a corner of opening b, by their places on their loops.
using Station = std::pair<size_t, size_t>;

/// \brief pairs the corners of two openings running the same way round so the pairs lie closest: a walk along both
/// loops at once, each step one corner on either loop or on both, the summed distance of the pairs the smallest.
/// A corner may pair with several of the other loop, so the counts need not match. The eight corners of b nearest a's
/// first are tried as its partner.
std::vector<Station> closestStations(const std::vector<glm::vec3>& p, const Loop& a_loop, const Loop& b_loop)
{
   const size_t n = a_loop.size(), m = b_loop.size();
   constexpr float none = std::numeric_limits<float>::max();
   const auto at = [&](size_t i, size_t j) { return i * (m + 1) + j; };
   std::vector<float> cost((n + 1) * (m + 1));
   std::vector<uint8_t> how((n + 1) * (m + 1));
   float best_total = none;
   std::vector<Station> best;
   // a's first corner pairs with one of the corners of b nearest it
   std::vector<size_t> starts(m);
   std::iota(starts.begin(), starts.end(), size_t{0});
   const auto most_starts = std::min<size_t>(m, 8);
   std::ranges::partial_sort(
      starts,
      starts.begin() + static_cast<std::ptrdiff_t>(most_starts),
      {},
      [&](size_t k) { return glm::distance(p[a_loop[0]], p[b_loop[k]]); }
   );
   starts.resize(most_starts);
   for (const size_t start : starts)
   {
      const auto d = [&](size_t i, size_t j) { return glm::distance(p[a_loop[i % n]], p[b_loop[(start + j) % m]]); };
      std::ranges::fill(cost, none);
      cost[at(0, 0)] = d(0, 0);
      for (size_t i = 0; i <= n; ++i)
      {
         for (size_t j = 0; j <= m; ++j)
         {
            const float here = cost[at(i, j)];
            if (here == none)
            {
               continue;
            }
            // 1: a steps, 2: b steps, 3: both step
            for (const uint8_t step : {uint8_t{1}, uint8_t{2}, uint8_t{3}})
            {
               const size_t i2 = i + (step & 1), j2 = j + (step >> 1);
               if ((i2 <= n) && (j2 <= m) && (here + d(i2, j2) < cost[at(i2, j2)]))
               {
                  cost[at(i2, j2)] = here + d(i2, j2);
                  how[at(i2, j2)] = step;
               }
            }
         }
      }
      if (cost[at(n, m)] >= best_total)
      {
         continue;
      }
      best_total = cost[at(n, m)];
      best.clear();
      for (size_t i = n, j = m; (i > 0) || (j > 0);)
      {
         const auto step = how[at(i, j)];
         i -= step & 1;
         j -= step >> 1;
         best.emplace_back(i % n, (start + j) % m);  // a walk back to a's first corner pairs it again
      }
      std::ranges::reverse(best);
   }
   return best;
}

/// \brief true if the corner halfway between the pair lies on the joined surface: both corners on a surface the
/// pieces share flush, which needs no crease between them.
bool pairIsFlush(const std::vector<glm::vec3>& p, uint32_t a_corner, uint32_t b_corner, const SolidField& joined, float fine)
{
   const auto s = joined.at(0.5f * (p[a_corner] + p[b_corner]));
   return s && (std::abs(s->value) < 0.02f * fine);
}

/// \brief bridges an opening of piece a with one of piece b where the pieces share a flush surface: paired corners on
/// the shared surface are joined by one quad straight across, the others by two rows meeting on the crease line.
/// Where the crease ends on a corner of an opening (an upright crease reaching a flush top) that corner is the
/// crease's last corner, so the opening steps past it alone and every face stays a quad.
/// `a_loop` runs the way a's faces run along it, `b_loop` the other way round.
bool bridgeFlush(
   PolygonMesh& mesh,
   const Loop& a_loop,
   const Loop& b_loop,
   const std::vector<Station>& stations,
   const WeldPiece& a,
   const WeldPiece& b,
   const SolidField& joined,
   float fine
)
{
   // The corners of either opening that lie on both surfaces: where a crease may end.
   std::unordered_set<uint32_t> on_both;
   for (const auto* loop : {&a_loop, &b_loop})
   {
      for (const auto v : *loop)
      {
         const auto sa = a.field.at(mesh.positions[v]), sb = b.field.at(mesh.positions[v]);
         if (sa && sb && (std::abs(sa->value) < 0.02f * fine) && (std::abs(sb->value) < 0.02f * fine))
         {
            on_both.insert(v);
         }
      }
   }
   std::vector<uint32_t> line;
   for (const auto [i, j] : stations)
   {
      const auto ai = a_loop[i], bj = b_loop[j];
      if (pairIsFlush(mesh.positions, ai, bj, joined, fine))
      {
         line.push_back(bj);
         continue;
      }
      const auto start = 0.5f * (mesh.positions[ai] + mesh.positions[bj]);
      auto corner = ontoCrossing(a, b, start, 0.25f * fine);
      if (!corner)
      {
         const auto shared = pulledOnto(joined, start);
         const auto s = joined.at(shared);
         if (!s || (std::abs(s->value) > 0.25f * fine))
         {
            giveUp("no corner found between the flush openings");
            return false;
         }
         corner = shared;
      }
      // The crease ends on a corner of either opening, one that lies on both surfaces: that corner is the crease's.
      // Near the end of a crease the corner found may have slid down it, so the end is looked for farther away.
      uint32_t nearest = 0;
      float nearest_distance = std::numeric_limits<float>::max();
      for (const auto* loop : {&a_loop, &b_loop})
      {
         for (const auto v : *loop)
         {
            const float distance = glm::distance(mesh.positions[v], *corner) * (on_both.contains(v) ? 0.25f : 1.f);
            if (distance < nearest_distance)
            {
               nearest_distance = distance;
               nearest = v;
            }
         }
      }
      if (nearest_distance < 0.15f * fine)
      {
         line.push_back(nearest);
         continue;
      }
      line.push_back(static_cast<uint32_t>(mesh.positions.size()));
      mesh.positions.push_back(*corner);
   }
   const auto first_new = mesh.faces.size();
   std::vector<const SolidField*> surface_of;
   const auto add = [&](PolygonFace face)
   {
      const auto c = face.corners;
      if ((c[0] == c[2]) || (c[1] == c[3]))
      {
         return;  // folded onto itself: it cancels out
      }
      std::vector<uint32_t> distinct;
      for (int k = 0; k < 4; ++k)
      {
         if (c[k] != c[(k + 3) % 4])
         {
            distinct.push_back(c[k]);
         }
      }
      if (distinct.size() == 4)
      {
         mesh.faces.push_back(face);
      }
      else if (distinct.size() == 3)
      {
         mesh.faces.push_back(PolygonFace{{distinct[0], distinct[1], distinct[2], distinct[2]}});
      }
   };
   for (size_t s = 0; s < stations.size(); ++s)
   {
      const auto s2 = (s + 1) % stations.size();
      const auto ai = a_loop[stations[s].first], ai2 = a_loop[stations[s2].first];
      const auto bj = b_loop[stations[s].second], bj2 = b_loop[stations[s2].second];
      const auto ms = line[s], ms2 = line[s2];
      const bool a_moves = ai2 != ai, b_moves = bj2 != bj, line_moves = ms2 != ms;
      if (a_moves)
      {
         add({{ai2, ai, ms, ms2}});
      }
      else if (line_moves)
      {
         add({{ai, ms, ms2, ms2}});
      }
      if (b_moves)
      {
         add({{ms2, ms, bj, bj2}});
      }
      else if (line_moves)
      {
         add({{ms2, ms, bj, bj}});
      }
   }
   for (size_t f = first_new; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      if (!isWellShaped(mesh.positions, face) || !facesOutward(mesh.positions, face, joined))
      {
         giveUp(!isWellShaped(mesh.positions, face) ? "badly shaped flush bridge face" : "flush bridge face turned over");
         return false;
      }
   }
   return true;
}

/// \brief which surface a corner of a weld lies on: a piece's own, or the line where both cross.
enum class Owner : uint8_t
{
   A,
   B,
   Crossing
};

/// \brief the middles of the triangles a flush bridge between the two openings would leave, or nothing if it fails.
/// `b_opening` runs the way b's faces run.
std::optional<std::vector<glm::vec3>> flushTriangles(
   PolygonMesh trial,
   const Loop& a_opening,
   const Loop& b_opening,
   const WeldPiece& a,
   const WeldPiece& b,
   const SolidField& joined,
   float fine
)
{
   const Loop b_loop(b_opening.rbegin(), b_opening.rend());
   const auto stations = closestStations(trial.positions, a_opening, b_loop);
   const auto first = trial.faces.size();
   if (!bridgeFlush(trial, a_opening, b_loop, stations, a, b, joined, fine))
   {
      return std::nullopt;
   }
   std::vector<glm::vec3> middles;
   for (size_t f = first; f < trial.faces.size(); ++f)
   {
      if (!trial.faces[f].quad())
      {
         middles.push_back(faceCentre(trial.positions, trial.faces[f]));
      }
   }
   return middles;
}

/// \brief where flush openings have different numbers of corners along a stretch (bars in quads of different
/// sizes), the flush bridge leaves a triangle: cuts rings of quads behind either opening in half, one at a time near
/// the triangles, while that leaves fewer.
void balanceFlushOpenings(
   PolygonMesh& mesh,
   Loop& a_opening,
   Loop& b_opening,
   std::vector<Owner>& owner,
   const WeldPiece& a,
   const WeldPiece& b,
   const SolidField& joined,
   float fine,
   float coarse
)
{
   constexpr int most_cuts = 8;
   constexpr size_t most_tries = 24;  // ring cuts tried per round, nearest the triangles first: a join stays quick
   for (int round = 0; round < most_cuts; ++round)
   {
      const auto triangles = flushTriangles(mesh, a_opening, b_opening, a, b, joined, fine);
      if (!triangles || triangles->empty())
      {
         return;
      }
      size_t fewest = triangles->size();
      std::optional<std::tuple<PolygonMesh, Loop, Loop, Owner>> best;
      std::vector<std::tuple<float, bool, size_t>> candidates;
      for (const bool on_a : {true, false})
      {
         const auto& opening = on_a ? a_opening : b_opening;
         for (size_t e = 0; e < opening.size(); ++e)
         {
            const auto middle = 0.5f * (mesh.positions[opening[e]] + mesh.positions[opening[(e + 1) % opening.size()]]);
            float nearest = std::numeric_limits<float>::max();
            for (const auto t : *triangles)
            {
               nearest = std::min(nearest, glm::distance(t, middle));
            }
            if (nearest < 1.5f * coarse)
            {
               candidates.emplace_back(nearest, on_a, e);
            }
         }
      }
      std::ranges::sort(candidates);
      if (candidates.size() > most_tries)
      {
         candidates.resize(most_tries);
      }
      {
         for (const auto& [distance, on_a, e] : candidates)
         {
            auto trial = mesh;
            auto trial_a = a_opening, trial_b = b_opening;
            if (!cutRing(trial, on_a ? trial_a : trial_b, e, 0.5f, on_a ? a.field : b.field))
            {
               continue;
            }
            const auto left = flushTriangles(trial, trial_a, trial_b, a, b, joined, fine);
            if (left && (left->size() < fewest))
            {
               fewest = left->size();
               best.emplace(std::move(trial), std::move(trial_a), std::move(trial_b), on_a ? Owner::A : Owner::B);
            }
         }
      }
      if (!best)
      {
         return;
      }
      std::tie(mesh, a_opening, b_opening, std::ignore) = std::move(*best);
      owner.resize(mesh.positions.size(), std::get<3>(*best));
   }
}

/// \brief evens out the corners around the seams: each moves towards the middle of its neighbours and back onto
/// its own piece's surface, unless a face around it would turn over or lose its shape. The corners on the
/// crossing line stay, so the crease stays sharp.
void relaxAroundSeams(
   PolygonMesh& mesh,
   const std::vector<uint32_t>& seam_corners,
   const std::vector<Owner>& owner,
   const WeldPiece& a,
   const WeldPiece& b,
   const SolidField* blended
)
{
   constexpr int passes = 4;
   const auto corners = static_cast<uint32_t>(mesh.positions.size());
   std::vector<std::vector<uint32_t>> neighbours(corners), faces_of(corners);
   for (uint32_t f = 0; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         neighbours[face.corners[k]].push_back(face.corners[(k + 1) % n]);
         neighbours[face.corners[(k + 1) % n]].push_back(face.corners[k]);
         faces_of[face.corners[k]].push_back(f);
      }
   }
   std::vector<bool> moving(corners, false);
   const auto onCrossing = [&](uint32_t v) { return owner[v] == Owner::Crossing; };
   for (const auto v : seam_corners)
   {
      moving[v] = true;
      for (const auto w : neighbours[v])
      {
         moving[w] = !onCrossing(w);
      }
   }
   // A corner on a sharp edge (where a flush top meets its side) stays too: sliding it would cut the edge off.
   for (uint32_t v = 0; v < corners; ++v)
   {
      for (size_t i = 0; moving[v] && (i < faces_of[v].size()); ++i)
      {
         const auto n = glm::normalize(faceNormal(mesh.positions, mesh.faces[faces_of[v][i]]));
         for (size_t k = i + 1; k < faces_of[v].size(); ++k)
         {
            if (glm::dot(n, glm::normalize(faceNormal(mesh.positions, mesh.faces[faces_of[v][k]]))) < 0.7f)
            {
               moving[v] = false;
               break;
            }
         }
      }
   }
   for (int pass = 0; pass < passes; ++pass)
   {
      for (uint32_t v = 0; v < corners; ++v)
      {
         if (!moving[v])
         {
            continue;
         }
         glm::vec3 centre(0.f);
         for (const auto w : neighbours[v])
         {
            centre += mesh.positions[w];
         }
         centre /= static_cast<float>(neighbours[v].size());
         // With a blend the corner follows the blended surface: the piece's own outside the band, the fillet or
         // bevel where relaxing pulls it into the band.
         const auto& own = blended ? *blended : ((owner[v] == Owner::A) ? a.field : b.field);
         auto target = centre;
         for (int step = 0; step < 4; ++step)
         {
            const auto sample = own.at(target);
            const float steepness = sample ? glm::dot(sample->gradient, sample->gradient) : 0.f;
            if (steepness < 0.0625f)
            {
               target = mesh.positions[v];
               break;
            }
            target -= sample->gradient * (sample->value / steepness);
         }
         std::vector<glm::vec3> before;
         for (const auto f : faces_of[v])
         {
            before.push_back(faceNormal(mesh.positions, mesh.faces[f]));
         }
         const auto original = mesh.positions[v];
         mesh.positions[v] = target;
         for (size_t k = 0; k < faces_of[v].size(); ++k)
         {
            const auto& face = mesh.faces[faces_of[v][k]];
            if (!isWellShaped(mesh.positions, face) || (glm::dot(faceNormal(mesh.positions, face), before[k]) <= 0.f))
            {
               mesh.positions[v] = original;
               break;
            }
         }
      }
   }
}

/// \brief moves a point onto the surface where the distance is zero, down its slope but never along `keep`, so a
/// point a share of the way from one opening to the other stays at that share.
std::optional<glm::vec3> ontoSurface(const SolidField& field, glm::vec3 p, glm::vec3 keep, float tolerance, float longest_step)
{
   constexpr int steps = 40;
   for (int k = 0; k < steps; ++k)
   {
      const auto s = field.at(p);
      if (!s)
      {
         return std::nullopt;
      }
      if (std::abs(s->value) < tolerance)
      {
         return p;
      }
      const auto across = s->gradient - keep * glm::dot(s->gradient, keep);
      const float slope = glm::dot(s->gradient, across);
      if (slope < 0.1f * glm::dot(s->gradient, s->gradient))
      {
         return std::nullopt;  // the surface runs along the way between the openings here
      }
      auto step = across * (s->value / slope);
      const float length = glm::length(step);
      if (length > longest_step)
      {
         step *= longest_step / length;
      }
      p -= step;
   }
   return std::nullopt;
}

/// \brief the average distance from a corner of one opening to the nearest corner of the other.
float gapBetween(const std::vector<glm::vec3>& positions, const Loop& a_loop, const Loop& b_loop)
{
   double sum = 0.0;
   for (const auto u : a_loop)
   {
      float nearest = std::numeric_limits<float>::max();
      for (const auto v : b_loop)
      {
         nearest = std::min(nearest, glm::distance(positions[u], positions[v]));
      }
      sum += nearest;
   }
   return static_cast<float>(sum / static_cast<double>(a_loop.size()));
}

/// \brief one try at joining two pieces with the openings `clearance` quads clear of the other piece. With `flush`,
/// openings that meet on a flush surface are bridged corner to corner; `tried_flush` tells whether any were.
std::optional<PolygonMesh> joinOnce(
   const WeldPiece& a,
   const WeldPiece& b,
   Join join,
   const SolidField* blended,
   float band,
   float clearance,
   bool flush_allowed,
   bool& tried_flush
)
{
   const float spacing_a = medianEdgeLength(a.mesh), spacing_b = medianEdgeLength(b.mesh);
   if ((spacing_a <= 0.f) || (spacing_b <= 0.f))
   {
      return giveUp("empty piece");
   }
   PolygonMesh mesh;
   mesh.positions = a.mesh.positions;
   mesh.positions.insert(mesh.positions.end(), b.mesh.positions.begin(), b.mesh.positions.end());
   const auto offset = static_cast<uint32_t>(a.mesh.positions.size());
   // A united piece keeps what lies outside the other, clear of it; an intersected one what lies well inside it.
   const bool inside = (join == Join::Intersect);
   // Where a's surface lies on b's and faces the same way (flush tops of a united D-pad), the two pieces share it:
   // a keeps its copy, b loses its own as lying near a, and the seam runs along the outline of the shared part.
   const bool keeps_shared = !inside && !blended;
   const auto onShared = [&](glm::vec3 p, glm::vec3 normal, const WeldPiece& other, float spacing)
   {
      // On the other surface, and a step out along the face clear of it: the direction of a sampled field is
      // blurred along its edges, a step is not.
      const float step = 0.25f * spacing;
      const auto s = other.field.at(p), out = other.field.at(p + step * normal);
      return s && out && (std::abs(s->value) < 0.05f * spacing) && (out->value > 0.5f * step);
   };
   const auto keep = [&](const PolygonFace& face, const WeldPiece& other, float margin, bool shares, float spacing)
   {
      const auto normal = glm::normalize(faceNormal(mesh.positions, face));
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         const auto p = mesh.positions[face.corners[k]];
         if (inside ? !isInsideOrNear(other.field, p, -margin) : isInsideOrNear(other.field, p, margin))
         {
            if (!shares || !onShared(p, normal, other, spacing))
            {
               return false;
            }
         }
      }
      return true;
   };
   // Only pieces that run into each other have a seam; a button in its hole only comes close.
   const auto pokesInto = [&](const PolygonMesh& mesh_, const WeldPiece& other)
   { return std::ranges::any_of(mesh_.positions, [&](glm::vec3 p) { return isInsideOrNear(other.field, p, 0.f) != inside; }); };
   if (!pokesInto(a.mesh, b) || !pokesInto(b.mesh, a))
   {
      return giveUp(!pokesInto(a.mesh, b) ? "a does not poke into b" : "b does not poke into a");
   }
   std::vector<PolygonFace> a_faces, b_faces;
   for (const auto& face : a.mesh.faces)
   {
      if (keep(face, b, band + clearance * spacing_a, keeps_shared, spacing_a))
      {
         a_faces.push_back(face);
      }
   }
   for (auto face : b.mesh.faces)
   {
      for (auto& corner : face.corners)
      {
         corner += offset;
      }
      if (keep(face, a, band + clearance * spacing_b, false, spacing_b))
      {
         b_faces.push_back(face);
      }
   }
   if ((a_faces.size() == a.mesh.faces.size()) || (b_faces.size() == b.mesh.faces.size()) || a_faces.empty() || b_faces.empty())
   {
      return giveUp(
         (a_faces.size() == a.mesh.faces.size())   ? "a keeps every face"
         : (b_faces.size() == b.mesh.faces.size()) ? "b keeps every face"
         : a_faces.empty()                         ? "a loses every face"
                                                   : "b loses every face"
      );
   }
   const auto a_loops = openings(a_faces), b_loops = openings(b_faces);
   if (!a_loops || !b_loops || (a_loops->size() != b_loops->size()))
   {
      if (std::getenv("RECIPE_LOG") && a_loops && b_loops)
      {
         std::fprintf(stderr, "  openings: a %zu, b %zu\n", a_loops->size(), b_loops->size());
      }
      return giveUp(!a_loops ? "a corner on two openings of a" : !b_loops ? "a corner on two openings of b" : "opening counts differ");
   }
   mesh.faces = std::move(a_faces);
   mesh.faces.insert(mesh.faces.end(), b_faces.begin(), b_faces.end());
   const float fine = std::min(spacing_a, spacing_b), coarse = std::max(spacing_a, spacing_b);
   Rows rows;
   const auto joined = joinedField(a.field, b.field, join, Blend::Sharp, 0.f);
   if (!blended)
   {
      // One line on the crossing: the crease stays sharp. Where the pieces share a flat surface there is no
      // crossing between the openings, only the shared surface: the line runs on it, halfway.
      rows.place = [&](glm::vec3 a_corner, glm::vec3 b_corner, size_t) -> std::optional<glm::vec3>
      {
         const auto start = 0.5f * (a_corner + b_corner);
         const float apart = 0.25f * glm::distance(a_corner, b_corner);
         const auto clear = [&](glm::vec3 p) {
            return (glm::distance(p, a_corner) > apart) && (glm::distance(p, b_corner) > apart) &&
                   (glm::distance(p, start) <= 2.f * coarse);
         };
         // Halfway between the openings already on the joined surface: the flat surface both pieces share.
         if (const auto s = joined.at(start); s && (std::abs(s->value) < 0.02f * fine))
         {
            return start;
         }
         const auto crossing = ontoCrossing(a, b, start, 0.25f * fine);
         if (crossing && clear(*crossing))
         {
            return crossing;
         }
         const auto shared = pulledOnto(joined, start);
         const auto s = joined.at(shared);
         if (s && (std::abs(s->value) < 0.25f * fine) && clear(shared))
         {
            return shared;
         }
         return std::nullopt;
      };
      // The new faces lie on the joined surface, a piece's own beside the crease and the shared one between flush
      // pieces, so they must face along it.
      rows.a_side = rows.b_side = &joined;
   }
   else
   {
      // Lines evenly spaced from one opening to the other, each corner pulled onto the blended surface, so the rows
      // run around the fillet or bevel like the rings of a turned part. A corner is pulled from straight between the
      // openings, or from the way over the sharp crease (down one surface and up the other), whichever lies nearer
      // the surface: from straight across a narrow slot it could reach the far wall, from the crease of a fillet the
      // two ends would swap.
      rows.place = [&](glm::vec3 a_corner, glm::vec3 b_corner, size_t line) -> std::optional<glm::vec3>
      {
         const float t = static_cast<float>(line + 1) / static_cast<float>(rows.lines + 1);
         auto start = glm::mix(a_corner, b_corner, t);
         auto corner = ontoSurface(*blended, start, glm::normalize(b_corner - a_corner), 0.02f * fine, 0.5f * fine);
         const auto crease = ontoCrossing(a, b, 0.5f * (a_corner + b_corner), 0.25f * fine);
         if (crease && (glm::distance(*crease, a_corner) + glm::distance(*crease, b_corner) < 2.f * glm::distance(a_corner, b_corner)))
         {
            const float first = glm::distance(a_corner, *crease), second = glm::distance(*crease, b_corner);
            const float way = t * (first + second);
            const bool on_a = (way < first) && (first > 0.f);
            const auto from = on_a ? a_corner : *crease, to = on_a ? *crease : b_corner;
            const auto over = glm::mix(from, to, on_a ? (way / first) : ((way - first) / std::max(second, 1e-12f)));
            const auto other = ontoSurface(*blended, over, glm::normalize(to - from), 0.02f * fine, 0.5f * fine);
            if (other && (!corner || (glm::distance(*other, over) < glm::distance(*corner, start))))
            {
               corner = other;
               start = over;
            }
         }
         if (!corner || (glm::distance(*corner, start) > coarse + band))
         {
            return std::nullopt;
         }
         return corner;
      };
      rows.a_side = rows.middle = rows.b_side = blended;
   }
   std::vector<bool> paired(b_loops->size(), false);
   std::vector<uint32_t> seam_corners;
   std::vector<Owner> owner(offset, Owner::A);
   owner.resize(mesh.positions.size(), Owner::B);
   for (const auto& a_loop : *a_loops)
   {
      const auto centre = centroid(mesh.positions, a_loop);
      size_t best = b_loops->size();
      for (size_t k = 0; k < b_loops->size(); ++k)
      {
         if (!paired[k] && ((best == b_loops->size()) || (glm::distance(centroid(mesh.positions, (*b_loops)[k]), centre) <
                                                          glm::distance(centroid(mesh.positions, (*b_loops)[best]), centre))))
         {
            best = k;
         }
      }
      paired[best] = true;
      auto a_opening = a_loop;
      auto b_opening = (*b_loops)[best];
      startWhereClosest(mesh.positions, a_opening, b_opening);
      if (keeps_shared && flush_allowed)
      {
         tried_flush = true;
         // Openings that meet on a flush surface pair up corner to corner as they are, once each has a corner where
         // an upright crease ends on the flush surface.
         addCreaseEnds(mesh, a_opening, b.field, a.field, fine);
         owner.resize(mesh.positions.size(), Owner::A);
         addCreaseEnds(mesh, b_opening, a.field, b.field, fine);
         owner.resize(mesh.positions.size(), Owner::B);
         const auto stationsOf = [&]() { return closestStations(mesh.positions, a_opening, Loop(b_opening.rbegin(), b_opening.rend())); };
         const auto flush = [&](const Station& s)
         { return pairIsFlush(mesh.positions, a_opening[s.first], b_opening[b_opening.size() - 1 - s.second], joined, fine); };
         if (std::ranges::any_of(stationsOf(), flush))
         {
            balanceFlushOpenings(mesh, a_opening, b_opening, owner, a, b, joined, fine, coarse);
            const Loop b_loop(b_opening.rbegin(), b_opening.rend());
            const auto stations = stationsOf();
            seam_corners.insert(seam_corners.end(), a_opening.begin(), a_opening.end());
            seam_corners.insert(seam_corners.end(), b_opening.begin(), b_opening.end());
            if (!bridgeFlush(mesh, a_opening, b_loop, stations, a, b, joined, fine))
            {
               return giveUp("flush bridge failed");
            }
            owner.resize(mesh.positions.size(), Owner::Crossing);
            continue;
         }
      }
      // The opening with fewer corners gets more, so both match and the bridge rows are quads.
      if (a_opening.size() < b_opening.size())
      {
         addCornersToOpening(mesh, a_opening, Loop(b_opening.rbegin(), b_opening.rend()), a.field);
         owner.resize(mesh.positions.size(), Owner::A);
      }
      else
      {
         addCornersToOpening(mesh, b_opening, Loop(a_opening.rbegin(), a_opening.rend()), b.field);
         owner.resize(mesh.positions.size(), Owner::B);
      }
      seam_corners.insert(seam_corners.end(), a_opening.begin(), a_opening.end());
      seam_corners.insert(seam_corners.end(), b_opening.begin(), b_opening.end());
      Loop b_loop(b_opening.rbegin(), b_opening.rend());
      if (blended)
      {
         // As many rows as quads of the finer piece fit across the band, at least two.
         const float gap = gapBetween(mesh.positions, a_opening, b_loop);
         rows.lines = static_cast<size_t>(std::max(2.f, std::round(gap / fine))) - 1;
      }
      if (!bridge(mesh, a_opening, std::move(b_loop), rows))
      {
         return giveUp("bridge failed");
      }
      owner.resize(mesh.positions.size(), Owner::Crossing);
   }
   relaxAroundSeams(mesh, seam_corners, owner, a, b, blended);
   mesh.removeUnusedCorners();
   const auto triangles = mesh.triangulate();
   if (!triangles.isWatertight())
   {
      return giveUp("not watertight");
   }
   if (!(triangles.volume() > 0.0))
   {
      return giveUp("volume not positive");
   }
   if (!std::ranges::all_of(mesh.faces, [&](const PolygonFace& face) { return isWellShaped(mesh.positions, face); }))
   {
      return giveUp("badly shaped face");
   }
   // The weld must not lose what both pieces enclose together. A coarse piece can lose a whole side to the cut,
   // and the bridge then squashes it. Gaining is fine: a narrow gap between a part and its recess is bridged over.
   if (inside || blended)
   {
      return mesh;  // a fillet or bevel changes the volume on purpose
   }
   constexpr double loss_tolerance = 0.2;
   const double volume_a = a.mesh.triangulate().volume(), volume_b = b.mesh.triangulate().volume();
   const auto& small = (volume_a < volume_b) ? a : b;
   const double together = volume_a + volume_b - sharedVolume(small, (&small == &a) ? b : a);
   if (triangles.volume() < together - loss_tolerance * std::min(volume_a, volume_b))
   {
      return giveUp("loses volume");
   }
   return mesh;
}

/// \brief the mesh with the edges `wanted` cut in three, and only the faces around them split: a quad with both of
/// two opposite sides cut becomes a row (or a grid) of quads, a quad with one side cut becomes four quads reaching
/// across to its uncut far side, so the cutting stops one quad out instead of running round the part along its rows
/// of quads. A side cut alone on a quad that has another side cut too gets its opposite side cut. A triangle may have
/// several sides cut and becomes quads fanned from its middle, with one triangle left. New corners are pulled onto
/// `field`. Nothing if no edge is wanted.
std::optional<PolygonMesh>
cutInThreeNear(const PolygonMesh& mesh, const SolidField& field, const std::function<bool(uint32_t, uint32_t)>& wanted)
{
   const auto key = [](uint32_t u, uint32_t v) { return edgeKey(std::min(u, v), std::max(u, v)); };
   std::unordered_set<uint64_t> cut;
   for (const auto& face : mesh.faces)
   {
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         if (wanted(face.corners[k], face.corners[(k + 1) % n]))
         {
            cut.insert(key(face.corners[k], face.corners[(k + 1) % n]));
         }
      }
   }
   if (cut.empty())
   {
      return std::nullopt;
   }
   const auto sidesCut = [&](const PolygonFace& face)
   {
      std::array<bool, 4> sides{};
      const int n = face.cornerCount();
      for (int k = 0; k < n; ++k)
      {
         sides[k] = cut.contains(key(face.corners[k], face.corners[(k + 1) % n]));
      }
      return sides;
   };
   for (bool changed = true; changed;)
   {
      changed = false;
      for (const auto& face : mesh.faces)
      {
         const auto sides = sidesCut(face);
         const auto count = std::ranges::count(sides, true);
         if (!face.quad())
         {
            continue;
         }
         if (count < 2)
         {
            continue;
         }
         for (int k = 0; k < 2; ++k)
         {
            if (sides[k] != sides[k + 2])
            {
               cut.insert(key(face.corners[k], face.corners[k + 1]));
               cut.insert(key(face.corners[k + 2], face.corners[(k + 3) % 4]));
               changed = true;
            }
         }
      }
   }
   PolygonMesh out;
   out.positions = mesh.positions;
   std::unordered_map<uint64_t, std::array<uint32_t, 2>> thirds;
   // the corners from u to v along their edge, ends included
   const auto along = [&](uint32_t u, uint32_t v) -> std::vector<uint32_t>
   {
      if (!cut.contains(key(u, v)))
      {
         return {u, v};
      }
      auto found = thirds.find(key(u, v));
      if (found == thirds.end())
      {
         const auto low = std::min(u, v), high = std::max(u, v);
         const auto first = static_cast<uint32_t>(out.positions.size());
         out.positions.push_back(mixedOnto(field, out.positions, {{low, 2.f / 3.f}, {high, 1.f / 3.f}}));
         out.positions.push_back(mixedOnto(field, out.positions, {{low, 1.f / 3.f}, {high, 2.f / 3.f}}));
         found = thirds.emplace(key(u, v), std::array<uint32_t, 2>{first, first + 1}).first;
      }
      auto [m1, m2] = found->second;
      if (u > v)
      {
         std::swap(m1, m2);
      }
      return {u, m1, m2, v};
   };
   const auto inside = [&](glm::vec3 p)
   {
      out.positions.push_back(pulledOnto(field, p));
      return static_cast<uint32_t>(out.positions.size() - 1);
   };
   for (const auto& face : mesh.faces)
   {
      const auto sides = sidesCut(face);
      const auto count = std::ranges::count(sides, true);
      const auto& c = face.corners;
      if (count == 0)
      {
         out.faces.push_back(face);
         continue;
      }
      const auto k = static_cast<int>(std::ranges::find(sides, true) - sides.begin());
      if (!face.quad())
      {
         // Fanned from a corner in the middle, two sides at a time: quads, and one triangle left over.
         Loop ring;
         for (int side = 0; side < 3; ++side)
         {
            const auto corners = along(c[(k + side) % 3], c[(k + side + 1) % 3]);
            ring.insert(ring.end(), corners.begin(), corners.end() - 1);
         }
         const auto middle = inside((out.positions[c[0]] + out.positions[c[1]] + out.positions[c[2]]) / 3.f);
         size_t i = 0;
         for (; i + 2 < ring.size(); i += 2)
         {
            out.faces.push_back(PolygonFace{{middle, ring[i], ring[i + 1], ring[i + 2]}});
         }
         out.faces.push_back(PolygonFace{{middle, ring[i], ring[(i + 1) % ring.size()], ring[(i + 1) % ring.size()]}});
         continue;
      }
      if (count == 1)
      {
         const auto a = c[k], b = c[(k + 1) % 4], cc = c[(k + 2) % 4], d = c[(k + 3) % 4];
         const auto e = along(a, b);
         const auto at = [&](float u, float v)
         {
            const auto& p = out.positions;
            return (1.f - u) * (1.f - v) * p[a] + u * (1.f - v) * p[b] + u * v * p[cc] + (1.f - u) * v * p[d];
         };
         const auto p1 = inside(at(1.f / 3.f, 0.5f)), p2 = inside(at(2.f / 3.f, 0.5f));
         out.faces.push_back(PolygonFace{{a, e[1], p1, d}});
         out.faces.push_back(PolygonFace{{e[1], e[2], p2, p1}});
         out.faces.push_back(PolygonFace{{e[2], b, cc, p2}});
         out.faces.push_back(PolygonFace{{p1, p2, cc, d}});
         continue;
      }
      const auto bottom = along(c[0], c[1]), top = along(c[3], c[2]), left = along(c[0], c[3]), right = along(c[1], c[2]);
      const auto n = bottom.size() - 1, m = left.size() - 1;
      std::vector<std::vector<uint32_t>> grid(m + 1, std::vector<uint32_t>(n + 1));
      for (size_t j = 0; j <= m; ++j)
      {
         for (size_t i = 0; i <= n; ++i)
         {
            if ((j == 0) || (j == m) || (i == 0) || (i == n))
            {
               grid[j][i] = (j == 0) ? bottom[i] : (j == m) ? top[i] : (i == 0) ? left[j] : right[j];
               continue;
            }
            const float u = static_cast<float>(i) / static_cast<float>(n), v = static_cast<float>(j) / static_cast<float>(m);
            const auto& p = out.positions;
            const auto coons = (1.f - v) * p[bottom[i]] + v * p[top[i]] + (1.f - u) * p[left[j]] + u * p[right[j]] -
                               ((1.f - u) * (1.f - v) * p[c[0]] + u * (1.f - v) * p[c[1]] + u * v * p[c[2]] + (1.f - u) * v * p[c[3]]);
            grid[j][i] = inside(coons);
         }
      }
      for (size_t j = 0; j < m; ++j)
      {
         for (size_t i = 0; i < n; ++i)
         {
            out.faces.push_back(PolygonFace{{grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]}});
         }
      }
   }
   return out;
}

/// \brief one try at joining, first bridging flush openings corner to corner and, if that does not close, as
/// openings of any other join.
std::optional<PolygonMesh>
joinOnce(const WeldPiece& a, const WeldPiece& b, Join join, const SolidField* blended, float band, float clearance)
{
   bool tried_flush = false;
   if (auto mesh = joinOnce(a, b, join, blended, band, clearance, true, tried_flush))
   {
      return mesh;
   }
   if (!tried_flush)
   {
      return std::nullopt;
   }
   giveUp("retrying without bridging flush openings corner to corner");
   return joinOnce(a, b, join, blended, band, clearance, false, tried_flush);
}

/// \brief the piece with its faces near `other` cut until no edge there is longer than `longest` quads of `other`: a
/// slot or recess smaller than the piece's quads leaves no corner inside it to cut away. Nothing when there is no
/// finer piece near.
std::optional<WeldPiece> finerNear(const WeldPiece& piece, const WeldPiece& other, float longest)
{
   // The other piece's quad size is read where the pieces meet: faces cut fine round earlier joins elsewhere (the
   // holes already cut into a shell) say nothing about the quads here.
   const auto other_box = bounds(other.mesh);
   const float other_spacing = medianEdgeLengthNear(other.mesh, bounds(piece.mesh), 0.f);
   if (!(other_spacing > 0.f))
   {
      return std::nullopt;
   }
   // Every face whose box meets the other piece's (a big face with a small hole in its middle among them) has its
   // edges clearly longer than the other's quads cut in three, and again, until they are about as short. The piece
   // grows by a bounded number of faces, so a join never takes long.
   constexpr int most_levels = 3;
   const size_t most_faces = 4 * piece.mesh.faces.size() + 4000;
   auto refined = piece.mesh;
   bool cut = false;
   for (int level = 0; level < most_levels; ++level)
   {
      const auto& positions = refined.positions;
      std::unordered_set<uint64_t> near;
      for (const auto& face : refined.faces)
      {
         Box box;
         for (int k = 0; k < face.cornerCount(); ++k)
         {
            box.min = glm::min(box.min, positions[face.corners[k]]);
            box.max = glm::max(box.max, positions[face.corners[k]]);
         }
         if (overlaps(box, other_box, other_spacing))
         {
            for (int k = 0; k < face.cornerCount(); ++k)
            {
               const auto u = face.corners[k], v = face.corners[(k + 1) % face.cornerCount()];
               near.insert(edgeKey(std::min(u, v), std::max(u, v)));
            }
         }
      }
      auto finer = cutInThreeNear(
         refined,
         piece.field,
         [&](uint32_t u, uint32_t v) {
            return near.contains(edgeKey(std::min(u, v), std::max(u, v))) &&
                   (glm::distance(positions[u], positions[v]) > longest * other_spacing);
         }
      );
      if (!finer || (finer->faces.size() > most_faces))
      {
         break;
      }
      refined = std::move(*finer);
      cut = true;
   }
   if (!cut)
   {
      return std::nullopt;
   }
   return WeldPiece{piece.id, std::move(refined), piece.field};
}

/// \brief joins two pieces, sharp when `blended` is null, else with a band `band` wide on each side of the crossing
/// rebuilt on the blended surface. The openings stay about a third of a quad clear of the other piece (and of the
/// blend), so the bridging rows are not slivers; a shallow cut or a thin part gets less clearance, and a feature
/// finer than the other piece's quads gets that piece's faces near it cut finer first.
std::optional<PolygonMesh> joinOverlap(const WeldPiece& a, const WeldPiece& b, Join join, const SolidField* blended, float band)
{
   constexpr std::array clearances{0.35f, 0.15f, 0.05f, 0.f};
   for (const float clearance : clearances)
   {
      if (auto mesh = joinOnce(a, b, join, blended, band, clearance))
      {
         return mesh;
      }
   }
   // Cut to about 1.25 quads of the other piece, else to about 2.5 (a hole in a face cut fine already can leave an
   // opening with far more corners than the hole has); both cut, else only one of them.
   bool retried = false;
   for (const float longest : {1.25f, 2.5f})
   {
      const auto fine_a = finerNear(a, b, longest), fine_b = finerNear(b, a, longest);
      if (!fine_a && !fine_b)
      {
         continue;
      }
      if (!retried)
      {
         giveUp("retrying with faces near the finer piece cut finer");
         retried = true;
      }
      std::vector<std::pair<const WeldPiece*, const WeldPiece*>> tries{{fine_a ? &*fine_a : &a, fine_b ? &*fine_b : &b}};
      if (fine_a && fine_b)
      {
         tries.emplace_back(&*fine_a, &b);
         tries.emplace_back(&a, &*fine_b);
      }
      for (const auto [first, second] : tries)
      {
         for (const float clearance : clearances)
         {
            if (auto mesh = joinOnce(*first, *second, join, blended, band, clearance))
            {
               return mesh;
            }
         }
      }
   }
   return std::nullopt;
}
/// \brief true if some face of `a` lies on the surface of `b`, facing the same way: the two pieces share a flush
/// surface there, as the tops of a D-pad's bars.
bool sharesFlushSurface(const WeldPiece& a, const WeldPiece& b)
{
   const float spacing = medianEdgeLength(a.mesh), step = 0.25f * spacing;
   return std::ranges::any_of(
      a.mesh.faces,
      [&](const PolygonFace& face)
      {
         const auto centre = faceCentre(a.mesh.positions, face);
         const auto normal = glm::normalize(faceNormal(a.mesh.positions, face));
         const auto s = b.field.at(centre), out = b.field.at(centre + step * normal);
         return s && out && (std::abs(s->value) < 0.05f * spacing) && (out->value > 0.5f * step);
      }
   );
}

/// \brief the sharp weld of two pieces with a flush surface, its corners near the crease moved onto the blended
/// surface: the shared surface rises where the blend lifts it and the creases round off into fillets. Nothing if a
/// face would turn over or lose its shape.
std::optional<PolygonMesh> sharpWeldOntoBlend(PolygonMesh mesh, const SolidField& blended)
{
   const auto before = mesh.positions;
   // Where the slope of a sampled field is blurred (the end of a crease on a flush bottom) a corner first steps out
   // along the way its faces look.
   std::vector<glm::vec3> outward(mesh.positions.size(), glm::vec3(0.f));
   for (const auto& face : mesh.faces)
   {
      const auto normal = faceNormal(before, face);
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         outward[face.corners[k]] += normal;
      }
   }
   const float tolerance = 0.02f * medianEdgeLength(mesh);
   for (size_t v = 0; v < mesh.positions.size(); ++v)
   {
      auto& p = mesh.positions[v];
      const auto pulled = pulledOnto(blended, p);
      const auto s = blended.at(pulled);
      if ((s && (std::abs(s->value) < tolerance)) || (glm::dot(outward[v], outward[v]) <= 0.f))
      {
         p = pulled;
         continue;
      }
      const auto here = blended.at(p);
      p = pulledOnto(blended, p - glm::normalize(outward[v]) * (here ? here->value : 0.f));
   }
   for (const auto& face : mesh.faces)
   {
      if (!isWellShaped(mesh.positions, face) || (glm::dot(faceNormal(mesh.positions, face), faceNormal(before, face)) <= 0.f))
      {
         return giveUp("a face turns over on the blended surface");
      }
   }
   if (!mesh.triangulate().isWatertight())
   {
      return giveUp("not watertight on the blended surface");
   }
   return mesh;
}
}  // namespace

std::optional<PolygonMesh> weldOverlap(const WeldPiece& a, const WeldPiece& b, Join join)
{
   return joinOverlap(a, b, join, nullptr, 0.f);
}

SolidField joinedField(const SolidField& a, const SolidField& b, Join join, Blend blend, float radius)
{
   return (join == Join::Unite) ? a.united(b, blend, radius) : a.intersected(b, blend, radius);
}

std::optional<PolygonMesh> blendOverlap(const WeldPiece& a, const WeldPiece& b, Join join, Blend blend, float radius)
{
   if ((blend == Blend::Sharp) || (radius <= 0.f))
   {
      return weldOverlap(a, b, join);
   }
   // Where a piece's surface lies within `radius` of the other piece, the blended surface leaves it: for the
   // smooth minimum the two distances differ by less than the radius there, for the bevel their sum is below it.
   const auto blended = joinedField(a.field, b.field, join, blend, radius);
   // A blend at least about a quad wide, or between flush pieces, joins sharp first (flush pieces with one copy of
   // their shared surface) and then takes the blend's shape: the quads already there run on over the fillet. A
   // narrower blend gets its own rows of quads, finer than the pieces'.
   const float fine = std::min(medianEdgeLength(a.mesh), medianEdgeLength(b.mesh));
   if ((join == Join::Unite) && ((radius >= 0.75f * fine) || sharesFlushSurface(a, b) || sharesFlushSurface(b, a)))
   {
      if (const auto sharp = weldOverlap(a, b, join))
      {
         if (auto mesh = sharpWeldOntoBlend(*sharp, blended))
         {
            return mesh;
         }
      }
   }
   return joinOverlap(a, b, join, &blended, radius);
}

WeldPiece complement(const WeldPiece& b)
{
   WeldPiece turned = b;
   for (auto& face : turned.mesh.faces)
   {
      const auto c = face.corners;
      face.corners = face.quad() ? std::array<uint32_t, 4>{c[0], c[3], c[2], c[1]} : std::array<uint32_t, 4>{c[0], c[2], c[1], c[1]};
   }
   turned.field = b.field.complement();
   return turned;
}

void weldPieces(std::vector<WeldPiece>& pieces, size_t budget)
{
   size_t total =
      std::ranges::fold_left(pieces, size_t{0}, [](size_t sum, const WeldPiece& piece) { return sum + runtimeTriangleCount(piece.mesh); });
   std::vector<Box> boxes;
   for (const auto& piece : pieces)
   {
      boxes.push_back(bounds(piece.mesh));
   }
   bool joined = true;
   while (joined)
   {
      joined = false;
      for (size_t i = 0; (i < pieces.size()) && !joined; ++i)
      {
         for (size_t j = i + 1; (j < pieces.size()) && !joined; ++j)
         {
            if (!overlaps(boxes[i], boxes[j], 0.f))
            {
               continue;
            }
            auto welded = weldOverlap(pieces[i], pieces[j]);
            if (!welded)
            {
               continue;
            }
            const auto after =
               total - runtimeTriangleCount(pieces[i].mesh) - runtimeTriangleCount(pieces[j].mesh) + runtimeTriangleCount(*welded);
            if (after > budget)
            {
               continue;
            }
            total = after;
            // The welded piece keeps the larger member's id.
            if (pieces[j].mesh.faces.size() > pieces[i].mesh.faces.size())
            {
               pieces[i].id = pieces[j].id;
            }
            pieces[i].mesh = std::move(*welded);
            pieces[i].field = pieces[i].field.united(pieces[j].field);
            boxes[i] = bounds(pieces[i].mesh);
            pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
            boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(j));
            joined = true;
         }
      }
   }
}
