#include "core/weldpieces.h"
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include "core/gridsurface.h"
#include "core/quadremesh.h"

namespace
{
using Loop = std::vector<uint32_t>;

/// \brief the distance in one field. A piece's field ends close around it; beyond, the distance grows by how far
/// the point lies outside, and the direction is the one at the field's edge.
std::optional<GridSample> sampleBeyond(const DistanceGrid& field, glm::vec3 p)
{
   const auto last = field.origin + glm::vec3(field.size - 1) * field.cell_size * 0.9999f;
   const auto inside = glm::clamp(p, field.origin, last);
   auto sample = sampleGrid(field, inside);
   if (sample)
   {
      sample->value += glm::distance(p, inside);
   }
   return sample;
}

/// \brief the distance to the nearest of the fields and the direction away from it.
std::optional<GridSample> distance(const std::vector<const DistanceGrid*>& fields, glm::vec3 p)
{
   std::optional<GridSample> nearest;
   for (const auto* field : fields)
   {
      const auto sample = sampleBeyond(*field, p);
      if (sample && (!nearest || (sample->value < nearest->value)))
      {
         nearest = sample;
      }
   }
   return nearest;
}

bool isInsideOrNear(const std::vector<const DistanceGrid*>& fields, glm::vec3 p, float margin)
{
   const auto sample = distance(fields, p);
   return sample && (sample->value < margin);
}

/// \brief the volume inside both pieces, counted on the sample grid of `small`.
double sharedVolume(const WeldPiece& small, const WeldPiece& other)
{
   double shared = 0.0;
   for (const auto* field : small.fields)
   {
      const double cell = static_cast<double>(field->cell_size) * field->cell_size * field->cell_size;
      for (int z = 0; z < field->size.z; ++z)
      {
         for (int y = 0; y < field->size.y; ++y)
         {
            for (int x = 0; x < field->size.x; ++x)
            {
               const glm::vec3 p = field->origin + glm::vec3(x, y, z) * field->cell_size;
               if ((field->at(x, y, z) < 0.f) && isInsideOrNear(other.fields, p, 0.f))
               {
                  shared += cell;
               }
            }
         }
      }
   }
   return shared;
}

int cornerCount(const PolygonFace& face)
{
   return face.quad() ? 4 : 3;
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
      const int n = cornerCount(face);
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
      const int n = cornerCount(face);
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
      const auto da = distance(a.fields, p), db = distance(b.fields, p);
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
   const auto da = distance(a.fields, p), db = distance(b.fields, p);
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
         const auto s = distance(piece->fields, p);
         const float steepness = s ? glm::dot(s->gradient, s->gradient) : 0.f;
         if (steepness < 0.0625f)
         {
            return std::nullopt;
         }
         p -= s->gradient * (s->value / steepness);
      }
   }
   const auto da = distance(a.fields, p), db = distance(b.fields, p);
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
   for (int k = 0; k < cornerCount(face); ++k)
   {
      sum += positions[face.corners[k]];
   }
   return sum / static_cast<float>(cornerCount(face));
}

/// \brief true if the face looks the way the surface it lies on faces.
bool facesOutward(const std::vector<glm::vec3>& positions, const PolygonFace& face, const WeldPiece& surface)
{
   const auto s = distance(surface.fields, faceCentre(positions, face));
   return s && (glm::dot(faceNormal(positions, face), s->gradient) > 0.f);
}

void removeUnusedCorners(PolygonMesh& mesh)
{
   std::vector<uint32_t> renumbered(mesh.positions.size(), UINT32_MAX);
   std::vector<glm::vec3> positions;
   for (auto& face : mesh.faces)
   {
      for (auto& corner : face.corners)
      {
         if (renumbered[corner] == UINT32_MAX)
         {
            renumbered[corner] = static_cast<uint32_t>(positions.size());
            positions.push_back(mesh.positions[corner]);
         }
         corner = renumbered[corner];
      }
   }
   mesh.positions = std::move(positions);
}

/// \brief bridges an opening of piece a with one of piece b by two rows of faces meeting on their crossing.
/// `a_loop` runs the way a's faces run along it; `b_loop` the other way round, so both go the same way around.
/// `fine` and `coarse` are the smaller and the larger quad size of the two pieces.
bool bridge(const WeldPiece& a, const WeldPiece& b, PolygonMesh& mesh, const Loop& a_loop, Loop b_loop, float fine, float coarse)
{
   const auto n = a_loop.size(), m = b_loop.size();
   if ((n < 3) || (m < 3))
   {
      return false;
   }
   const auto& p = mesh.positions;
   const auto nearest = std::ranges::min_element(b_loop, {}, [&](uint32_t v) { return glm::distance(p[v], p[a_loop[0]]); });
   std::ranges::rotate(b_loop, nearest);
   const auto a_shares = lengthShares(p, a_loop), b_shares = lengthShares(p, b_loop);

   // Walk both loops together, a step on one or both at a time, keeping their length shares level.
   std::vector<std::pair<size_t, size_t>> stations{{0, 0}};
   for (size_t i = 0, j = 0; (i < n) || (j < m);)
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
   }
   stations.pop_back();  // the last station is the first

   // The line where the surfaces cross gets as many corners as the shorter opening, so the row on that side is
   // all quads; the row on the other side takes a triangle wherever its opening has a corner more.
   const bool a_is_coarse = n <= m;
   const auto advances = [&](size_t s, bool on_a_side)
   {
      const auto next = (s + 1) % stations.size();
      return on_a_side ? (stations[next].first != stations[s].first) : (stations[next].second != stations[s].second);
   };
   std::vector<size_t> line_of(stations.size());
   std::vector<uint32_t> line;
   for (size_t s = 0; s < stations.size(); ++s)
   {
      if ((s > 0) && advances(s - 1, a_is_coarse))
      {
         line_of[s] = line.size();
      }
      else if (s > 0)
      {
         line_of[s] = line_of[s - 1];
         continue;
      }
      const auto [i, j] = stations[s];
      const auto start = 0.5f * (mesh.positions[a_loop[i % n]] + mesh.positions[b_loop[j % m]]);
      const auto crossing = ontoCrossing(a, b, start, 0.25f * fine);
      if (!crossing || (glm::distance(*crossing, start) > 2.f * coarse))
      {
         return false;
      }
      line.push_back(static_cast<uint32_t>(mesh.positions.size()));
      mesh.positions.push_back(*crossing);
   }
   const auto first_new = mesh.faces.size();
   std::vector<bool> on_a;
   const auto add = [&](PolygonFace face, bool a_side)
   {
      mesh.faces.push_back(face);
      on_a.push_back(a_side);
   };
   for (size_t s = 0; s < stations.size(); ++s)
   {
      const auto [i, j] = stations[s];
      const auto [i2, j2] = stations[(s + 1) % stations.size()];
      const auto ai = a_loop[i % n], ai2 = a_loop[i2 % n], bj = b_loop[j % m], bj2 = b_loop[j2 % m];
      const auto ms = line[line_of[s] % line.size()], ms2 = line[(advances(s, a_is_coarse) ? line_of[s] + 1 : line_of[s]) % line.size()];
      const bool a_moves = ai2 != ai, b_moves = bj2 != bj, line_moves = ms2 != ms;
      if (a_moves && line_moves)
      {
         add({{ai2, ai, ms, ms2}}, true);
      }
      else if (a_moves)
      {
         add({{ai2, ai, ms, ms}}, true);
      }
      else if (line_moves)
      {
         add({{ai, ms, ms2, ms2}}, true);
      }
      if (b_moves && line_moves)
      {
         add({{ms2, ms, bj, bj2}}, false);
      }
      else if (b_moves)
      {
         add({{ms, bj, bj2, bj2}}, false);
      }
      else if (line_moves)
      {
         add({{ms2, ms, bj, bj}}, false);
      }
   }
   for (size_t f = first_new; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      if (!isWellShaped(mesh.positions, face) || !facesOutward(mesh.positions, face, on_a[f - first_new] ? a : b))
      {
         return false;
      }
   }
   return true;
}

/// \brief evens out the corners around the seams: each moves towards the middle of its neighbours and back onto
/// its own piece's surface, unless a face around it would turn over or lose its shape. The corners on the
/// crossing line stay, so the crease stays sharp.
void relaxAroundSeams(
   PolygonMesh& mesh,
   const std::vector<uint32_t>& seam_corners,
   uint32_t a_count,
   uint32_t b_count,
   const WeldPiece& a,
   const WeldPiece& b
)
{
   constexpr int passes = 4;
   const auto corners = static_cast<uint32_t>(mesh.positions.size());
   std::vector<std::vector<uint32_t>> neighbours(corners), faces_of(corners);
   for (uint32_t f = 0; f < mesh.faces.size(); ++f)
   {
      const auto& face = mesh.faces[f];
      const int n = cornerCount(face);
      for (int k = 0; k < n; ++k)
      {
         neighbours[face.corners[k]].push_back(face.corners[(k + 1) % n]);
         neighbours[face.corners[(k + 1) % n]].push_back(face.corners[k]);
         faces_of[face.corners[k]].push_back(f);
      }
   }
   std::vector<bool> moving(corners, false);
   const auto onCrossing = [&](uint32_t v) { return v >= a_count + b_count; };
   for (const auto v : seam_corners)
   {
      moving[v] = true;
      for (const auto w : neighbours[v])
      {
         moving[w] = !onCrossing(w);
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
         const auto& own = v < a_count ? a : b;
         auto target = centre;
         for (int step = 0; step < 4; ++step)
         {
            const auto sample = distance(own.fields, target);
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
}  // namespace

std::optional<PolygonMesh> weldOverlap(const WeldPiece& a, const WeldPiece& b)
{
   // Keep the openings about a third of a quad clear of the other piece, so the bridging rows are not slivers.
   constexpr float clearance = 0.35f;
   const float spacing_a = medianEdgeLength(a.mesh), spacing_b = medianEdgeLength(b.mesh);
   if ((spacing_a <= 0.f) || (spacing_b <= 0.f))
   {
      return std::nullopt;
   }
   PolygonMesh mesh;
   mesh.positions = a.mesh.positions;
   mesh.positions.insert(mesh.positions.end(), b.mesh.positions.begin(), b.mesh.positions.end());
   const auto offset = static_cast<uint32_t>(a.mesh.positions.size());
   const auto keep = [&](const PolygonFace& face, const WeldPiece& other, float margin)
   {
      for (int k = 0; k < cornerCount(face); ++k)
      {
         if (isInsideOrNear(other.fields, mesh.positions[face.corners[k]], margin))
         {
            return false;
         }
      }
      return true;
   };
   // Only pieces that run into each other have a seam; a button in its hole only comes close.
   const auto pokesInto = [&](const PolygonMesh& mesh_, const WeldPiece& other)
   { return std::ranges::any_of(mesh_.positions, [&](glm::vec3 p) { return isInsideOrNear(other.fields, p, 0.f); }); };
   if (!pokesInto(a.mesh, b) || !pokesInto(b.mesh, a))
   {
      return std::nullopt;
   }
   std::vector<PolygonFace> a_faces, b_faces;
   for (const auto& face : a.mesh.faces)
   {
      if (keep(face, b, clearance * spacing_a))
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
      if (keep(face, a, clearance * spacing_b))
      {
         b_faces.push_back(face);
      }
   }
   if ((a_faces.size() == a.mesh.faces.size()) || (b_faces.size() == b.mesh.faces.size()) || a_faces.empty() || b_faces.empty())
   {
      return std::nullopt;  // no overlap, or one piece lies inside the other
   }
   const auto a_loops = openings(a_faces), b_loops = openings(b_faces);
   if (!a_loops || !b_loops || (a_loops->size() != b_loops->size()))
   {
      return std::nullopt;
   }
   mesh.faces = std::move(a_faces);
   mesh.faces.insert(mesh.faces.end(), b_faces.begin(), b_faces.end());
   std::vector<bool> paired(b_loops->size(), false);
   std::vector<uint32_t> seam_corners;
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
      seam_corners.insert(seam_corners.end(), a_loop.begin(), a_loop.end());
      seam_corners.insert(seam_corners.end(), (*b_loops)[best].begin(), (*b_loops)[best].end());
      Loop b_loop((*b_loops)[best].rbegin(), (*b_loops)[best].rend());
      if (!bridge(a, b, mesh, a_loop, std::move(b_loop), std::min(spacing_a, spacing_b), std::max(spacing_a, spacing_b)))
      {
         return std::nullopt;
      }
   }
   relaxAroundSeams(mesh, seam_corners, offset, static_cast<uint32_t>(b.mesh.positions.size()), a, b);
   removeUnusedCorners(mesh);
   const auto triangles = mesh.triangulate();
   if (!triangles.isWatertight() || !(triangles.volume() > 0.0) ||
       !std::ranges::all_of(mesh.faces, [&](const PolygonFace& face) { return isWellShaped(mesh.positions, face); }))
   {
      return std::nullopt;
   }
   // The weld must not lose what both pieces enclose together. A coarse piece can lose a whole side to the cut,
   // and the bridge then squashes it. Gaining is fine: a narrow gap between a part and its recess is bridged over.
   constexpr double loss_tolerance = 0.2;
   const double volume_a = a.mesh.triangulate().volume(), volume_b = b.mesh.triangulate().volume();
   const auto& small = (volume_a < volume_b) ? a : b;
   const double together = volume_a + volume_b - sharedVolume(small, (&small == &a) ? b : a);
   if (triangles.volume() < together - loss_tolerance * std::min(volume_a, volume_b))
   {
      return std::nullopt;
   }
   return mesh;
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
            pieces[i].fields.insert(pieces[i].fields.end(), pieces[j].fields.begin(), pieces[j].fields.end());
            boxes[i] = bounds(pieces[i].mesh);
            pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
            boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(j));
            joined = true;
         }
      }
   }
}
