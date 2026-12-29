#include "core/weldpieces.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <glm/geometric.hpp>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <cstdio>
#include <cstdlib>
#include "core/gridsurface.h"
#include "core/quadremesh.h"
#include "core/refinemesh.h"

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

/// \brief the volume inside both pieces, counted on the sample grid of `small`.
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
   return shared;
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
   std::unordered_map<uint32_t, uint32_t> next;
   for (const auto key : edges)
   {
      const auto from = static_cast<uint32_t>(key >> 32), to = static_cast<uint32_t>(key);
      if (!edges.contains(edgeKey(to, from)) && !next.emplace(from, to).second)
      {
         return std::nullopt;
      }
   }
   std::vector<Loop> loops;
   while (!next.empty())
   {
      Loop loop{next.begin()->first};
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
bool facesOutward(const std::vector<glm::vec3>& positions, const PolygonFace& face, const SolidField& surface)
{
   const auto s = surface.at(faceCentre(positions, face));
   return s && (glm::dot(faceNormal(positions, face), s->gradient) > 0.f);
}

/// \brief moves a point a few steps down the slope of `field` onto its surface; the point as it was if the field is
/// too flat there.
glm::vec3 pulledOnto(const SolidField& field, glm::vec3 p)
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
      target -= sample->gradient * (sample->value / steepness);
   }
   return target;
}

/// \brief the median edge length of a closed loop.
float medianOf(const std::vector<glm::vec3>& positions, const Loop& loop)
{
   std::vector<float> lengths;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      lengths.push_back(glm::distance(positions[loop[i]], positions[loop[(i + 1) % loop.size()]]));
   }
   std::ranges::nth_element(lengths, lengths.begin() + lengths.size() / 2);
   return lengths[lengths.size() / 2];
}

/// \brief which edges of the opening `coarse` to cut in three so its corners pair up one to one with those of the
/// opening `fine` (both running the same way round), the pairs lying as close as they can: a walk along both loops
/// at once, each step either one edge on both or one edge of `coarse`, cut, against three of `fine`. With an odd
/// difference one step takes two edges of `fine` against one uncut edge, which leaves a triangle. Nothing to cut
/// if no such walk exists (`fine` has more than three corners to each of `coarse`).
std::vector<bool> edgesToCut(const std::vector<glm::vec3>& positions, const Loop& coarse, const Loop& fine, const std::vector<bool>& cuttable)
{
   const size_t n = coarse.size(), m = fine.size();
   std::vector<bool> cut(n, false);
   if ((m <= n) || (m > 3 * n))
   {
      return cut;
   }
   const auto c = [&](size_t i, float t)
   { return glm::mix(positions[coarse[i % n]], positions[coarse[(i + 1) % n]], t); };
   const auto nearest = std::ranges::min_element(fine, {}, [&](uint32_t v) { return glm::distance(positions[v], positions[coarse[0]]); });
   const auto first = static_cast<size_t>(nearest - fine.begin());
   const float odd_step_cost = 4.f * medianOf(positions, coarse);
   constexpr float none = std::numeric_limits<float>::max();
   enum Step : uint8_t
   {
      Even,
      Cut,
      Odd
   };
   float best_total = none;
   for (const int shift : {-2, -1, 0, 1, 2})
   {
      const auto f = [&](size_t j) { return positions[fine[(first + m + static_cast<size_t>(shift + static_cast<int>(m)) + j) % m]]; };
      std::vector<float> cost((n + 1) * (m + 1), none);
      std::vector<Step> how((n + 1) * (m + 1), Even);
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
            const auto relax = [&](size_t j2, float add, Step step)
            {
               if ((j2 <= m) && (here + add < cost[at(i + 1, j2)]))
               {
                  cost[at(i + 1, j2)] = here + add;
                  how[at(i + 1, j2)] = step;
               }
            };
            relax(j + 1, glm::distance(c(i, 1.f), f(j + 1)), Even);
            if (cuttable[i])
            {
               relax(j + 3, glm::distance(c(i, 1.f / 3.f), f(j + 1)) + glm::distance(c(i, 2.f / 3.f), f(j + 2)) + glm::distance(c(i, 1.f), f(j + 3)), Cut);
            }
            if ((m - n) % 2 == 1)
            {
               relax(j + 2, odd_step_cost + glm::distance(c(i, 1.f), f(j + 2)), Odd);
            }
         }
      }
      // At most one odd step: each costs far more than any pairing could save.
      if (cost[at(n, m)] >= best_total)
      {
         continue;
      }
      best_total = cost[at(n, m)];
      std::ranges::fill(cut, false);
      for (size_t i = n, j = m; i > 0; --i)
      {
         const auto step = how[at(i, j)];
         cut[i - 1] = (step == Cut);
         j -= (step == Even) ? 1 : (step == Cut) ? 3 : 2;
      }
   }
   return cut;
}

/// \brief gives the opening `loop` (running the way its faces run) as many corners as the opening `other` (running
/// the same way round) while its faces stay quads: an edge of the opening is cut in three and its quad A B C D (A B
/// on the opening) becomes four, two side by side along the opening, one at each end reaching across to C and D,
/// and one along C D. The edges are chosen so the corners of both openings pair up closest; at most one cut per
/// face; the faces beyond stay as they are. New corners are pulled onto `field`.
void addCornersToOpening(PolygonMesh& mesh, Loop& loop, const Loop& other, const SolidField& field)
{
   if (other.size() < loop.size() + 2)
   {
      return;
   }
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
   std::vector<bool> cuttable(loop.size());
   for (size_t i = 0; i < loop.size(); ++i)
   {
      cuttable[i] = face_of.contains(edgeKey(loop[i], loop[(i + 1) % loop.size()]));
   }
   const auto cut = edgesToCut(mesh.positions, loop, other, cuttable);
   std::unordered_set<size_t> cut_faces;
   std::vector<std::vector<uint32_t>> inserted(loop.size());
   for (size_t i = 0; i < loop.size(); ++i)
   {
      if (!cut[i])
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
      const auto& p = mesh.positions;
      const auto at = [&](float along, float across)
      { return glm::mix(glm::mix(p[a], p[b], along), glm::mix(p[d], p[c], along), across); };
      const std::array<glm::vec3, 4> placed{at(1.f / 3.f, 0.f), at(2.f / 3.f, 0.f), at(1.f / 3.f, 0.5f), at(2.f / 3.f, 0.5f)};
      const auto m1 = static_cast<uint32_t>(mesh.positions.size());
      for (const auto q : placed)
      {
         mesh.positions.push_back(pulledOnto(field, q));
      }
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
   Loop longer;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      longer.push_back(loop[i]);
      longer.insert(longer.end(), inserted[i].begin(), inserted[i].end());
   }
   loop = std::move(longer);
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
      for (size_t turn = 0; turn < m; ++turn)
      {
         float sum = 0.f;
         for (size_t i = 0; i < n; ++i)
         {
            sum += glm::distance(p[a_loop[i]], p[b_loop[(i + turn) % m]]);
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

/// \brief which surface a corner of a weld lies on: a piece's own, or the line where both cross.
enum class Owner : uint8_t
{
   A,
   B,
   Crossing
};

/// \brief evens out the corners around the seams: each moves towards the middle of its neighbours and back onto
/// its own piece's surface, unless a face around it would turn over or lose its shape. The corners on the
/// crossing line stay, so the crease stays sharp.
void relaxAroundSeams(PolygonMesh& mesh, const std::vector<uint32_t>& seam_corners, const std::vector<Owner>& owner, const WeldPiece& a, const WeldPiece& b, const SolidField* blended)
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

/// \brief one try at joining two pieces with the openings `clearance` quads clear of the other piece.
std::optional<PolygonMesh> joinOnce(const WeldPiece& a, const WeldPiece& b, Join join, const SolidField* blended, float band, float clearance)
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
      return giveUp((a_faces.size() == a.mesh.faces.size()) ? "a keeps every face"
                    : (b_faces.size() == b.mesh.faces.size()) ? "b keeps every face"
                    : a_faces.empty()                         ? "a loses every face"
                                                              : "b loses every face");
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
         const auto clear = [&](glm::vec3 p)
         { return (glm::distance(p, a_corner) > apart) && (glm::distance(p, b_corner) > apart) && (glm::distance(p, start) <= 2.f * coarse); };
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
      // run around the fillet or bevel like the rings of a turned part.
      rows.place = [&](glm::vec3 a_corner, glm::vec3 b_corner, size_t line) -> std::optional<glm::vec3>
      {
         const float t = static_cast<float>(line + 1) / static_cast<float>(rows.lines + 1);
         const auto start = glm::mix(a_corner, b_corner, t);
         const auto corner = ontoSurface(*blended, start, glm::normalize(b_corner - a_corner), 0.02f * fine, 0.5f * fine);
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
      // The opening with fewer corners gets more, so both match and the bridge rows are quads.
      auto a_opening = a_loop;
      auto b_opening = (*b_loops)[best];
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

/// \brief the piece with its faces near `other` cut to the quad size of `other`, when `other` is clearly finer: a
/// slot or recess smaller than the piece's quads leaves no corner inside it to cut away. Nothing when there is no
/// finer piece near.
std::optional<WeldPiece> finerNear(const WeldPiece& piece, const WeldPiece& other)
{
   const float spacing = medianEdgeLength(piece.mesh), other_spacing = medianEdgeLength(other.mesh);
   if ((other_spacing <= 0.f) || (other_spacing > 0.75f * spacing))
   {
      return std::nullopt;
   }
   const auto box = bounds(other.mesh);
   const auto near = [&](glm::vec3 p)
   { return glm::all(glm::greaterThanEqual(p, box.min - spacing)) && glm::all(glm::lessThanEqual(p, box.max + spacing)); };
   const auto& positions = piece.mesh.positions;
   auto refined = refineEdges(
      piece.mesh,
      [&](uint32_t u, uint32_t v)
      {
         if (!near(positions[u]) && !near(positions[v]))
         {
            return 1;
         }
         return std::max(1, static_cast<int>(std::ceil(glm::distance(positions[u], positions[v]) / other_spacing)));
      }
   );
   if (refined.faces.size() == piece.mesh.faces.size())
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
   const auto fine_a = finerNear(a, b), fine_b = finerNear(b, a);
   if (!fine_a && !fine_b)
   {
      return std::nullopt;
   }
   giveUp("retrying with faces near the finer piece cut finer");
   for (const float clearance : clearances)
   {
      if (auto mesh = joinOnce(fine_a ? *fine_a : a, fine_b ? *fine_b : b, join, blended, band, clearance))
      {
         return mesh;
      }
   }
   return std::nullopt;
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
