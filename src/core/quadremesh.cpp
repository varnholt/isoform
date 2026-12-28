#include "core/quadremesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include "core/gridsurface.h"
#include "core/meshmetrics.h"

// The Instant Meshes headers define `cout` as a silent stream; keep them after the standard headers.
#include "dedge.h"
#include "extract.h"
#include "field.h"
#include "meshstats.h"
#include "normal.h"
#include "subdivide.h"

namespace
{
using Polygon = std::vector<uint32_t>;

struct PolygonSoup
{
   std::vector<glm::vec3> positions;
   std::vector<Polygon> polygons;
};

constexpr int quarter_turns = 4;          // a cross field: four directions, a square lattice
constexpr float minimum_quality = 1e-4f;  // triangle quality far below a sliver (about 0.01): only true degenerates

/// \brief turns the extraction's face table into polygons. A column whose last two corners agree is one edge of
/// a polygon with more or fewer than four corners: corner 2 names the polygon, corners 0 and 1 the edge.
std::vector<Polygon> collectPolygons(const MatrixXu& faces)
{
   std::vector<Polygon> polygons;
   std::map<uint32_t, std::map<uint32_t, uint32_t>> irregular;
   for (Eigen::Index f = 0; f < faces.cols(); ++f)
   {
      if (faces(2, f) == faces(3, f))
      {
         irregular[faces(2, f)][faces(0, f)] = faces(1, f);
         continue;
      }
      polygons.push_back({faces(0, f), faces(1, f), faces(2, f), faces(3, f)});
   }
   for (const auto& [name, next] : irregular)
   {
      Polygon polygon;
      auto corner = next.begin()->first;
      while (polygon.size() <= next.size())
      {
         polygon.push_back(corner);
         const auto found = next.find(corner);
         if (found == next.end())
         {
            polygon.clear();  // an open chain: leave the gap to the hole filling
            break;
         }
         corner = found->second;
         if (corner == polygon.front())
         {
            break;
         }
      }
      if (polygon.size() >= 3)
      {
         polygons.push_back(std::move(polygon));
      }
   }
   return polygons;
}

PolygonSoup extractFieldAlignedPolygons(const Mesh& surface, size_t quadCount, float crease, int smoothing)
{
   MatrixXu faces(3, surface.triangleCount());
   for (size_t t = 0; t < surface.triangleCount(); ++t)
   {
      for (int k = 0; k < 3; ++k)
      {
         faces(k, t) = surface.indices[t * 3 + k];
      }
   }
   MatrixXf vertices(3, surface.positions.size());
   for (size_t v = 0; v < surface.positions.size(); ++v)
   {
      vertices.col(v) = Vector3f(surface.positions[v].x, surface.positions[v].y, surface.positions[v].z);
   }

   constexpr bool deterministic = true;
   const auto stats = compute_mesh_stats(faces, vertices, deterministic);
   const Float spacing = std::sqrt(stats.mSurfaceArea / static_cast<Float>(quadCount));

   VectorXu vertex_to_edge, edge_to_edge;
   VectorXb boundary, non_manifold;
   // The field needs several samples per quad: refine long input edges first.
   if ((stats.mMaximumEdgeLength * 2 > spacing) || (stats.mMaximumEdgeLength > stats.mAverageEdgeLength * 2))
   {
      build_dedge(faces, vertices, vertex_to_edge, edge_to_edge, boundary, non_manifold);
      subdivide(
         faces,
         vertices,
         vertex_to_edge,
         edge_to_edge,
         boundary,
         non_manifold,
         std::min(spacing / 2, static_cast<Float>(stats.mAverageEdgeLength * 2)),
         deterministic
      );
   }
   build_dedge(faces, vertices, vertex_to_edge, edge_to_edge, boundary, non_manifold);
   auto adjacency = generate_adjacency_matrix_uniform(faces, vertex_to_edge, edge_to_edge, non_manifold);
   MatrixXf normals;
   std::set<uint32_t> crease_in, crease_out;
   generate_crease_normals(faces, vertices, vertex_to_edge, edge_to_edge, boundary, non_manifold, crease, normals, crease_in);
   VectorXf areas;
   compute_dual_vertex_areas(faces, vertices, vertex_to_edge, edge_to_edge, non_manifold, areas);

   MultiResolutionHierarchy hierarchy;
   hierarchy.setE2E(std::move(edge_to_edge));
   hierarchy.setAdj(std::move(adjacency));
   hierarchy.setF(std::move(faces));
   hierarchy.setV(std::move(vertices));
   hierarchy.setA(std::move(areas));
   hierarchy.setN(std::move(normals));
   hierarchy.setScale(spacing);
   hierarchy.build(deterministic);
   hierarchy.resetSolution();

   constexpr bool extrinsic = true;
   Optimizer optimizer(hierarchy, false);
   optimizer.setRoSy(quarter_turns);
   optimizer.setPoSy(quarter_turns);
   optimizer.setExtrinsic(extrinsic);
   optimizer.optimizeOrientations(-1);
   optimizer.notify();
   optimizer.wait();
   optimizer.optimizePositions(-1);
   optimizer.notify();
   optimizer.wait();
   optimizer.shutdown();

   std::vector<std::vector<TaggedLink>> graph;
   MatrixXf corners, corner_normals, face_normals;
   extract_graph(hierarchy, extrinsic, quarter_turns, quarter_turns, graph, corners, corner_normals, crease_in, crease_out, deterministic);
   MatrixXu quads;
   constexpr bool fill_holes = true, pure_quad = false;
   extract_faces(
      graph,
      corners,
      corner_normals,
      face_normals,
      quads,
      quarter_turns,
      hierarchy.scale(),
      crease_out,
      fill_holes,
      pure_quad,
      nullptr,
      smoothing
   );

   PolygonSoup soup;
   soup.positions.reserve(corners.cols());
   for (Eigen::Index v = 0; v < corners.cols(); ++v)
   {
      soup.positions.emplace_back(corners(0, v), corners(1, v), corners(2, v));
   }
   soup.polygons = collectPolygons(quads);
   return soup;
}

/// \brief splits every polygon into quads, one per corner, through new corners at the middle of its edges and at
/// its centre, as one step of Catmull-Clark subdivision does (without moving the old corners). Each quad becomes
/// four, a triangle three, a pentagon five: the result is quads only.
void splitIntoQuadsOnly(PolygonSoup& soup)
{
   std::unordered_map<uint64_t, uint32_t> middles;
   const auto middle = [&](uint32_t a, uint32_t b)
   {
      const auto [found, added] = middles.try_emplace(edgeKey(a, b), static_cast<uint32_t>(soup.positions.size()));
      if (added)
      {
         soup.positions.push_back((soup.positions[a] + soup.positions[b]) * 0.5f);
      }
      return found->second;
   };
   std::vector<Polygon> quads;
   for (const auto& polygon : soup.polygons)
   {
      const auto n = polygon.size();
      glm::vec3 sum(0.f);
      for (auto corner : polygon)
      {
         sum += soup.positions[corner];
      }
      const auto centre = static_cast<uint32_t>(soup.positions.size());
      soup.positions.push_back(sum / static_cast<float>(n));
      for (size_t i = 0; i < n; ++i)
      {
         const auto previous = polygon[(i + n - 1) % n], corner = polygon[i], next = polygon[(i + 1) % n];
         quads.push_back({corner, middle(corner, next), centre, middle(previous, corner)});
      }
   }
   soup.polygons = std::move(quads);
}

/// \brief merges corners at the same position, which the extraction sometimes leaves on both sides of a seam.
void weldCoincidentCorners(PolygonSoup& soup)
{
   std::map<std::array<float, 3>, uint32_t> first;
   std::vector<uint32_t> merged(soup.positions.size());
   for (uint32_t v = 0; v < soup.positions.size(); ++v)
   {
      const auto& p = soup.positions[v];
      merged[v] = first.try_emplace({p.x, p.y, p.z}, v).first->second;
   }
   for (auto& polygon : soup.polygons)
   {
      for (auto& corner : polygon)
      {
         corner = merged[corner];
      }
   }
}

/// \brief drops repeated corners; a polygon whose corners collapse below three is dropped.
void removeRepeatedCorners(std::vector<Polygon>& polygons)
{
   for (auto& polygon : polygons)
   {
      Polygon unique;
      for (auto corner : polygon)
      {
         if (std::ranges::find(unique, corner) == unique.end())
         {
            unique.push_back(corner);
         }
      }
      polygon = unique.size() == polygon.size() ? std::move(polygon) : Polygon{};
   }
   std::erase_if(polygons, [](const Polygon& polygon) { return polygon.size() < 3; });
}

float worstTriangleQuality(const std::vector<glm::vec3>& positions, std::initializer_list<std::array<uint32_t, 3>> triangles)
{
   float worst = 1.f;
   for (const auto& [a, b, c] : triangles)
   {
      worst = std::min(worst, triangleQuality(positions[a], positions[b], positions[c]));
   }
   return worst;
}

PolygonFace triangleFace(uint32_t a, uint32_t b, uint32_t c)
{
   return {{a, b, c, c}};
}

/// \brief cuts polygons with more than four corners into quads, plus one triangle for an odd count. Each cut
/// takes the four consecutive corners whose two halves are best shaped.
std::vector<PolygonFace> splitIntoQuadsAndTriangles(const std::vector<glm::vec3>& positions, std::vector<Polygon> polygons)
{
   std::vector<PolygonFace> faces;
   for (auto& polygon : polygons)
   {
      while (polygon.size() > 4)
      {
         const auto n = polygon.size();
         size_t best = 0;
         float best_quality = -1.f;
         for (size_t i = 0; i < n; ++i)
         {
            const auto a = polygon[i], b = polygon[(i + 1) % n], c = polygon[(i + 2) % n], d = polygon[(i + 3) % n];
            const float quality = worstTriangleQuality(positions, {{a, b, c}, {a, c, d}});
            if (quality > best_quality)
            {
               best_quality = quality;
               best = i;
            }
         }
         faces.push_back({{polygon[best], polygon[(best + 1) % n], polygon[(best + 2) % n], polygon[(best + 3) % n]}});
         // Keep corners best and best + 3; the two between them are now inside the cut-off quad.
         const auto first = (best + 1) % n, second = (best + 2) % n;
         polygon.erase(polygon.begin() + std::max(first, second));
         polygon.erase(polygon.begin() + std::min(first, second));
      }
      if (polygon.size() == 4)
      {
         faces.push_back({{polygon[0], polygon[1], polygon[2], polygon[3]}});
      }
      else
      {
         faces.push_back(triangleFace(polygon[0], polygon[1], polygon[2]));
      }
   }
   return faces;
}

template <typename Visit>
void forEachEdge(const PolygonFace& face, const Visit& visit)
{
   const int n = face.cornerCount();
   for (int k = 0; k < n; ++k)
   {
      visit(face.corners[k], face.corners[(k + 1) % n]);
   }
}

/// \brief removes faces that cannot be part of a closed surface: faces without area, and every face on an edge
/// that more than two faces share or that two faces run along in the same direction. The holes they leave are
/// filled afterwards.
void removeBrokenFaces(const std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces)
{
   std::unordered_map<uint64_t, int> directed, undirected;
   for (const auto& face : faces)
   {
      forEachEdge(
         face,
         [&](uint32_t a, uint32_t b)
         {
            ++directed[directedEdgeKey(a, b)];
            ++undirected[edgeKey(a, b)];
         }
      );
   }
   std::erase_if(
      faces,
      [&](const PolygonFace& face)
      {
         bool broken = !isWellShaped(positions, face);
         forEachEdge(
            face, [&](uint32_t a, uint32_t b) { broken |= (directed[directedEdgeKey(a, b)] > 1) || (undirected[edgeKey(a, b)] > 2); }
         );
         return broken;
      }
   );
}

/// \brief splits a loop that passes a corner twice into simple loops, so no new face joins a corner to itself.
std::vector<Polygon> splitAtRepeatedCorners(Polygon loop)
{
   std::vector<Polygon> loops;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      const auto again = std::find(loop.begin() + static_cast<std::ptrdiff_t>(i) + 1, loop.end(), loop[i]);
      if (again != loop.end())
      {
         loops.emplace_back(loop.begin() + static_cast<std::ptrdiff_t>(i), again);
         loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(i), again);
         i = static_cast<size_t>(-1);  // the loop changed: look again from its start
      }
   }
   loops.push_back(std::move(loop));
   return loops;
}

/// \brief removes a triangle whose three corners lie in a row, where one face's edge passes a corner of its
/// neighbours (a T-junction): the corner on the edge becomes a corner of that face, re-split if it then has five.
bool removeFlatTriangle(const std::vector<glm::vec3>& positions, const Polygon& hole, std::vector<PolygonFace>& faces)
{
   const auto squared = [&](uint32_t a, uint32_t b) { return glm::dot(positions[a] - positions[b], positions[a] - positions[b]); };
   size_t middle = 0;
   for (size_t i = 1; i < 3; ++i)
   {
      if (squared(hole[(i + 1) % 3], hole[(i + 2) % 3]) > squared(hole[(middle + 1) % 3], hole[(middle + 2) % 3]))
      {
         middle = i;
      }
   }
   const auto before = hole[(middle + 2) % 3], corner = hole[middle], after = hole[(middle + 1) % 3];
   // The triangle has the edge after -> before; the face across the long edge runs before -> after.
   for (auto face = faces.begin(); face != faces.end(); ++face)
   {
      const int n = face->cornerCount();
      for (int k = 0; k < n; ++k)
      {
         if ((face->corners[k] == before) && (face->corners[(k + 1) % n] == after))
         {
            // Every cut starts at the new corner, so no piece has it in a straight row between two others.
            Polygon p{corner};
            for (int j = 1; j <= n; ++j)
            {
               p.push_back(face->corners[(k + j) % n]);
            }
            faces.erase(face);
            faces.push_back({{p[0], p[1], p[2], p[3]}});
            if (p.size() == 5)
            {
               faces.push_back(triangleFace(p[0], p[3], p[4]));
            }
            return true;
         }
      }
   }
   return false;
}

/// \brief removes every triangle without area left by the extraction or the hole filling. The corners of one that
/// has no face across its long edge go to `trouble`; the gap it leaves is filled in the next round.
void removeFlatTriangles(const std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces, std::vector<uint32_t>& trouble)
{
   const auto is_flat = [&](const PolygonFace& face)
   {
      const auto& c = face.corners;
      return !face.quad() && (triangleQuality(positions[c[0]], positions[c[1]], positions[c[2]]) <= minimum_quality);
   };
   // Each removal can re-split one neighbour; a bounded number of rounds keeps a bad case from cycling.
   size_t rounds = faces.size();
   for (auto flat = std::ranges::find_if(faces, is_flat); flat != faces.end(); flat = std::ranges::find_if(faces, is_flat))
   {
      const Polygon triangle(flat->corners.begin(), flat->corners.begin() + 3);
      faces.erase(flat);
      const bool resplit = (rounds > 0) && removeFlatTriangle(positions, triangle, faces);
      rounds -= (rounds > 0) ? 1 : 0;
      if (!resplit)
      {
         trouble.insert(trouble.end(), triangle.begin(), triangle.end());
      }
   }
}

/// \brief closes a hole with a fan of triangles around a new corner at its centre. The new edges all end at the new
/// corner, so they cannot double an edge of the surface; the corner moves onto the surface with the others later.
void fillHoleAroundCentre(
   std::vector<glm::vec3>& positions,
   const Polygon& hole,
   std::unordered_set<uint64_t>& edges,
   std::vector<PolygonFace>& faces
)
{
   glm::vec3 centre(0.f);
   for (auto corner : hole)
   {
      centre += positions[corner];
   }
   const auto middle = static_cast<uint32_t>(positions.size());
   positions.push_back(centre / static_cast<float>(hole.size()));
   for (size_t i = 0; i < hole.size(); ++i)
   {
      const auto a = hole[i], b = hole[(i + 1) % hole.size()];
      faces.push_back(triangleFace(middle, a, b));
      edges.insert(edgeKey(middle, a));
   }
}

/// \brief closes one simple hole, given as its corners in the winding the new faces need: a quad for four
/// corners, otherwise triangles, each time cutting off the best shaped corner whose new edge is not an edge of
/// the surface already. When no corner can be cut that way (the corners around the hole are already joined
/// across it), the hole gets a fan around a new centre corner instead. `edges` holds every undirected edge and
/// gains the new ones.
void fillHole(std::vector<glm::vec3>& positions, Polygon hole, std::unordered_set<uint64_t>& edges, std::vector<PolygonFace>& faces)
{
   if (hole.size() < 3)
   {
      return;  // a loop of two corners goes back along one edge: nothing to close
   }
   if ((hole.size() == 4) && !edges.contains(edgeKey(hole[0], hole[2])) && !edges.contains(edgeKey(hole[1], hole[3])) &&
       (worstTriangleQuality(positions, {{hole[0], hole[1], hole[2]}, {hole[0], hole[2], hole[3]}}) > minimum_quality))
   {
      faces.push_back({{hole[0], hole[1], hole[2], hole[3]}});
      return;
   }
   while (hole.size() > 3)
   {
      const auto n = hole.size();
      std::optional<size_t> best;
      float best_quality = -1.f;
      for (size_t i = 0; i < n; ++i)
      {
         const auto before = hole[(i + n - 1) % n], after = hole[(i + 1) % n];
         if (edges.contains(edgeKey(before, after)))
         {
            continue;
         }
         const float quality = triangleQuality(positions[before], positions[hole[i]], positions[after]);
         if (quality > best_quality)
         {
            best_quality = quality;
            best = i;
         }
      }
      if (!best)
      {
         fillHoleAroundCentre(positions, hole, edges, faces);
         return;
      }
      const auto before = hole[(*best + n - 1) % n], after = hole[(*best + 1) % n];
      faces.push_back(triangleFace(before, hole[*best], after));
      edges.insert(edgeKey(before, after));
      hole.erase(hole.begin() + static_cast<std::ptrdiff_t>(*best));
   }
   faces.push_back(triangleFace(hole[0], hole[1], hole[2]));
}

/// \brief finds the open loops of edges that only one face uses and closes each one. The corners of an open
/// chain that cannot be followed back to its start go to `trouble`.
void fillHoles(std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces, std::vector<uint32_t>& trouble)
{
   std::unordered_set<uint64_t> directed, undirected;
   for (const auto& face : faces)
   {
      forEachEdge(
         face,
         [&](uint32_t a, uint32_t b)
         {
            directed.insert(directedEdgeKey(a, b));
            undirected.insert(edgeKey(a, b));
         }
      );
   }
   // A hole runs against the faces around it: the open edge a -> b becomes the hole edge b -> a.
   std::multimap<uint32_t, uint32_t> open;
   for (const auto& face : faces)
   {
      forEachEdge(
         face,
         [&](uint32_t a, uint32_t b)
         {
            if (!directed.contains(directedEdgeKey(b, a)))
            {
               open.emplace(b, a);
            }
         }
      );
   }
   while (!open.empty())
   {
      Polygon loop;
      auto edge = open.begin();
      const auto start = edge->first;
      bool closed = true;
      while (true)
      {
         loop.push_back(edge->first);
         const auto next = edge->second;
         open.erase(edge);
         if (next == start)
         {
            break;
         }
         edge = open.find(next);
         if (edge == open.end())
         {
            loop.push_back(next);
            closed = false;
            break;
         }
      }
      if (!closed)
      {
         trouble.insert(trouble.end(), loop.begin(), loop.end());
         continue;
      }
      for (auto& hole : splitAtRepeatedCorners(std::move(loop)))
      {
         fillHole(positions, std::move(hole), undirected, faces);
      }
   }
}

/// \brief drops pieces of fewer faces than a cube has, such as two faces folded onto each other where the
/// extraction pinched a thin wall: they enclose nothing and only break the triangulation.
void removeFoldedPieces(std::vector<PolygonFace>& faces)
{
   constexpr size_t smallest_closed_piece = 6;
   std::unordered_map<uint64_t, std::vector<uint32_t>> faces_on_edge;
   for (uint32_t f = 0; f < faces.size(); ++f)
   {
      forEachEdge(faces[f], [&](uint32_t a, uint32_t b) { faces_on_edge[edgeKey(a, b)].push_back(f); });
   }
   std::vector<int> piece(faces.size(), -1);
   std::vector<size_t> piece_size;
   for (uint32_t seed = 0; seed < faces.size(); ++seed)
   {
      if (piece[seed] >= 0)
      {
         continue;
      }
      const int id = static_cast<int>(piece_size.size());
      piece_size.push_back(0);
      std::vector<uint32_t> open{seed};
      piece[seed] = id;
      while (!open.empty())
      {
         const auto f = open.back();
         open.pop_back();
         ++piece_size.back();
         forEachEdge(
            faces[f],
            [&](uint32_t a, uint32_t b)
            {
               for (auto neighbour : faces_on_edge[edgeKey(a, b)])
               {
                  if (piece[neighbour] < 0)
                  {
                     piece[neighbour] = id;
                     open.push_back(neighbour);
                  }
               }
            }
         );
      }
   }
   size_t index = 0;
   std::erase_if(faces, [&](const PolygonFace&) { return piece_size[piece[index++]] < smallest_closed_piece; });
}

/// \brief turns quads whose stored diagonal (corners 0 and 2) is already an edge or another quad's diagonal,
/// so the runtime triangulation never doubles an edge.
void chooseFreeDiagonals(std::vector<PolygonFace>& faces)
{
   std::unordered_set<uint64_t> used;
   for (const auto& face : faces)
   {
      forEachEdge(face, [&](uint32_t a, uint32_t b) { used.insert(edgeKey(a, b)); });
   }
   for (auto& face : faces)
   {
      if (!face.quad())
      {
         continue;
      }
      auto& c = face.corners;
      if (used.contains(edgeKey(c[0], c[2])))
      {
         c = {c[1], c[2], c[3], c[0]};
      }
      used.insert(edgeKey(c[0], c[2]));
   }
}

/// \brief adds the corners of every face that keeps the surface from closing: a face without a usable shape,
/// every face on an edge that only one face uses, that more than two faces share, or that two faces run along in
/// the same direction, every quad whose diagonal is already an edge or another quad's diagonal, which the
/// runtime triangulation would double, and two corners at the same place (two sides of a thin part moved onto
/// one point), which pinch the surface.
void findTroubleCorners(const std::vector<glm::vec3>& positions, const std::vector<PolygonFace>& faces, std::vector<uint32_t>& trouble)
{
   std::unordered_map<uint64_t, int> directed, undirected;
   for (const auto& face : faces)
   {
      forEachEdge(
         face,
         [&](uint32_t a, uint32_t b)
         {
            ++directed[directedEdgeKey(a, b)];
            ++undirected[edgeKey(a, b)];
         }
      );
   }
   for (const auto& face : faces)
   {
      bool broken = !isWellShaped(positions, face);
      forEachEdge(
         face,
         [&](uint32_t a, uint32_t b) {
            broken |=
               (directed[directedEdgeKey(a, b)] > 1) || (undirected[edgeKey(a, b)] != 2) || !directed.contains(directedEdgeKey(b, a));
         }
      );
      if (broken)
      {
         trouble.insert(trouble.end(), face.corners.begin(), face.corners.begin() + face.cornerCount());
      }
   }
   std::unordered_set<uint64_t> diagonals;
   for (const auto& face : faces)
   {
      const auto diagonal = edgeKey(face.corners[0], face.corners[2]);
      if (face.quad() && (undirected.contains(diagonal) || !diagonals.insert(diagonal).second))
      {
         trouble.insert(trouble.end(), face.corners.begin(), face.corners.end());
      }
   }
   constexpr float same_place = 1e5f;  // corners closer than 0.01 micrometres count as one place
   std::map<std::array<int64_t, 3>, uint32_t> corner_at;
   for (const auto& face : faces)
   {
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         const auto corner = face.corners[k];
         const auto place = glm::round(positions[corner] * same_place);
         const auto [found, added] =
            corner_at.try_emplace({static_cast<int64_t>(place.x), static_cast<int64_t>(place.y), static_cast<int64_t>(place.z)}, corner);
         if (found->second != corner)
         {
            trouble.push_back(found->second);
            trouble.push_back(corner);
         }
      }
   }
}

/// \brief removes every face that touches one of the `trouble` corners, which opens a wider hole around them.
void carveAround(const std::vector<uint32_t>& trouble, std::vector<PolygonFace>& faces)
{
   const std::unordered_set<uint32_t> corners(trouble.begin(), trouble.end());
   std::erase_if(
      faces,
      [&](const PolygonFace& face)
      {
         return std::ranges::any_of(
            face.corners.begin(), face.corners.begin() + face.cornerCount(), [&](uint32_t c) { return corners.contains(c); }
         );
      }
   );
}

/// \brief closes what the extraction left open. A spot that cannot be closed as it is gets its faces removed one
/// ring further each round and is closed again, so a bad spot costs a few faces around it and never the rest of
/// the surface. Returns false if the surface is still open after the last round.
bool closeSurface(std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces)
{
   constexpr int rounds = 8;
   for (int round = 0; round < rounds; ++round)
   {
      std::vector<uint32_t> trouble;
      fillHoles(positions, faces, trouble);
      removeFlatTriangles(positions, faces, trouble);
      chooseFreeDiagonals(faces);
      findTroubleCorners(positions, faces, trouble);
      if (trouble.empty())
      {
         return true;
      }
      carveAround(trouble, faces);
   }
   return false;
}

/// \brief how far a quad is from a flat square: the fold between its two halves (1 - cosine), the worst corner
/// (|cosine|, 0 for a right angle) and its longest edge over its shortest.
struct QuadShape
{
   float fold = 0.f, corner = 0.f, stretch = 1.f;
   float cost() const
   {
      return fold + corner + (1.f - 1.f / stretch);
   }
   bool within(const QuadShape& limit) const
   {
      return (fold <= limit.fold) && (corner <= limit.corner) && (stretch <= limit.stretch);
   }
   QuadShape loosened(const QuadShape& other) const
   {
      return {std::max(fold, other.fold), std::max(corner, other.corner), std::max(stretch, other.stretch)};
   }
};

/// \brief returns the shape of a quad, or nothing if a corner is bent inwards or an edge has no length.
std::optional<QuadShape> quadShape(const std::vector<glm::vec3>& positions, const Polygon& quad)
{
   const auto& p0 = positions[quad[0]];
   const auto first = glm::cross(positions[quad[1]] - p0, positions[quad[2]] - p0);
   const auto second = glm::cross(positions[quad[2]] - p0, positions[quad[3]] - p0);
   const auto first_length = glm::length(first), second_length = glm::length(second);
   if ((first_length <= 0.f) || (second_length <= 0.f))
   {
      return std::nullopt;
   }
   QuadShape shape;
   shape.fold = 1.f - glm::dot(first, second) / (first_length * second_length);
   const auto up = first / first_length + second / second_length;
   float shortest = INFINITY, longest = 0.f;
   for (size_t i = 0; i < 4; ++i)
   {
      const auto& p = positions[quad[i]];
      const auto next = positions[quad[(i + 1) % 4]] - p;
      const auto previous = positions[quad[(i + 3) % 4]] - p;
      const auto length = glm::length(next);
      if ((length <= 0.f) || (glm::length(previous) <= 0.f) || (glm::dot(glm::cross(next, previous), up) <= 0.f))
      {
         return std::nullopt;
      }
      shortest = std::min(shortest, length);
      longest = std::max(longest, length);
      shape.corner = std::max(shape.corner, std::abs(glm::dot(next / length, glm::normalize(previous))));
   }
   shape.stretch = longest / shortest;
   return shape;
}

Polygon cornersOf(const PolygonFace& face)
{
   return Polygon(face.corners.begin(), face.corners.begin() + face.cornerCount());
}

/// \brief joins two faces along their one shared edge, which `first` runs along as a -> b and `second` as b -> a.
/// Returns nothing if they share more than that edge.
std::optional<Polygon> joinAlong(const Polygon& first, const Polygon& second, uint32_t a, uint32_t b)
{
   const auto rotated = [](const Polygon& polygon, uint32_t start)
   {
      Polygon result(polygon.size());
      const auto at = std::ranges::find(polygon, start) - polygon.begin();
      for (size_t i = 0; i < polygon.size(); ++i)
      {
         result[i] = polygon[(at + i) % polygon.size()];
      }
      return result;
   };
   Polygon joined = rotated(first, b);    // b ... a
   const auto rest = rotated(second, a);  // a ... b: keep the corners between them
   joined.insert(joined.end(), rest.begin() + 1, rest.end() - 1);
   auto sorted = joined;
   std::ranges::sort(sorted);
   if (std::ranges::adjacent_find(sorted) != sorted.end())
   {
      return std::nullopt;
   }
   return joined;
}

/// \brief returns an edge `face` shares with `other`, in the direction `face` runs along it.
std::optional<std::pair<uint32_t, uint32_t>> sharedEdge(const Polygon& face, const Polygon& other)
{
   for (size_t i = 0; i < face.size(); ++i)
   {
      const auto a = face[i], b = face[(i + 1) % face.size()];
      for (size_t k = 0; k < other.size(); ++k)
      {
         if ((other[k] == b) && (other[(k + 1) % other.size()] == a))
         {
            return std::pair{a, b};
         }
      }
   }
   return std::nullopt;
}

/// \brief turns pairs of triangles into quads. Two neighbouring triangles become one quad directly. A triangle
/// with quads around it is moved across a short row of quads towards the nearest other triangle: the triangle and
/// the quad beside it form a five-cornered face, which is cut again so that the triangle comes out on the far
/// side. When the two triangles meet, they become a quad. Every quad this makes must keep a usable shape, or the
/// move is not made. A closed surface always has an even number of triangles, so most of them find a partner.
void pairTriangles(const std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces)
{
   constexpr size_t longest_row = 6;  // quads a triangle may be moved across
   constexpr uint32_t none = ~0u;
   std::unordered_map<uint64_t, std::array<uint32_t, 2>> faces_on_edge;
   std::unordered_set<uint64_t> edges;
   const auto link = [&](uint32_t f)
   {
      forEachEdge(
         faces[f],
         [&](uint32_t a, uint32_t b)
         {
            auto [slot, added] = faces_on_edge.try_emplace(edgeKey(a, b), std::array{none, none});
            slot->second[slot->second[0] == none ? 0 : 1] = f;
            edges.insert(edgeKey(a, b));
         }
      );
   };
   const auto unlink = [&](uint32_t f)
   {
      forEachEdge(
         faces[f],
         [&](uint32_t a, uint32_t b)
         {
            auto& slot = faces_on_edge[edgeKey(a, b)];
            for (auto& entry : slot)
            {
               entry = (entry == f) ? none : entry;
            }
            if ((slot[0] == none) && (slot[1] == none))
            {
               edges.erase(edgeKey(a, b));
            }
         }
      );
   };
   const auto neighbours = [&](uint32_t f)
   {
      std::vector<uint32_t> result;
      forEachEdge(
         faces[f],
         [&](uint32_t a, uint32_t b)
         {
            for (auto other : faces_on_edge[edgeKey(a, b)])
            {
               if ((other != none) && (other != f))
               {
                  result.push_back(other);
               }
            }
         }
      );
      return result;
   };
   for (uint32_t f = 0; f < faces.size(); ++f)
   {
      link(f);
   }

   // A quad this makes may be as far from a square as `good`, or as the quads it replaces and the quads around
   // the two triangles already are (on a rough surface they are all folded and skewed), but never beyond `worst`.
   const QuadShape good{1.f - std::cos(glm::radians(25.f)), std::cos(glm::radians(40.f)), 3.f};
   const QuadShape worst{1.f - std::cos(glm::radians(60.f)), std::cos(glm::radians(30.f)), 4.f};
   const auto limitAround = [&](const std::vector<uint32_t>& path)
   {
      auto limit = good;
      const auto widen = [&](uint32_t f)
      {
         if (faces[f].quad())
         {
            if (const auto shape = quadShape(positions, cornersOf(faces[f])))
            {
               limit = limit.loosened(*shape);
            }
         }
      };
      for (auto f : path)
      {
         widen(f);
      }
      for (auto f : {path.front(), path.back()})
      {
         for (auto other : neighbours(f))
         {
            widen(other);
         }
      }
      return QuadShape{std::min(limit.fold, worst.fold), std::min(limit.corner, worst.corner), std::min(limit.stretch, worst.stretch)};
   };

   // Tries to move the triangle path.front() along the quads of the path into the triangle path.back().
   std::vector<bool> removed(faces.size(), false);
   const auto move = [&](const std::vector<uint32_t>& path)
   {
      const auto limit = limitAround(path);
      const auto usable = [&](const Polygon& quad) -> std::optional<float>
      {
         const auto shape = quadShape(positions, quad);
         return (shape && shape->within(limit)) ? std::optional(shape->cost()) : std::nullopt;
      };
      Polygon triangle = cornersOf(faces[path.front()]);
      std::vector<Polygon> quads;
      std::unordered_set<uint64_t> new_edges;
      for (size_t i = 1; i < path.size(); ++i)
      {
         const auto next = cornersOf(faces[path[i]]);
         const auto edge = sharedEdge(triangle, next);
         if (!edge)
         {
            return false;
         }
         const auto joined = joinAlong(triangle, next, edge->first, edge->second);
         if (!joined)
         {
            return false;
         }
         if (i + 1 == path.size())
         {
            // Two triangles: the joined face is the quad; its corners 1 and 3 must not be joined already.
            if ((joined->size() != 4) || edges.contains(edgeKey((*joined)[1], (*joined)[3])) || !usable(*joined))
            {
               return false;
            }
            quads.push_back(*joined);
            break;
         }
         // Cut the five-cornered face so the triangle holds the edge towards the next face on the path.
         const auto ahead = sharedEdge(next, cornersOf(faces[path[i + 1]]));
         if ((joined->size() != 5) || !ahead)
         {
            return false;
         }
         const auto& p = *joined;
         const auto j = static_cast<size_t>(std::ranges::find(p, ahead->first) - p.begin());
         std::optional<float> best;
         Polygon best_quad, best_triangle;
         uint64_t best_cut = 0;
         for (const size_t start : {(j + 4) % 5, j})
         {
            // The triangle is p[start], p[start + 1], p[start + 2]; the cut joins p[start] and p[start + 2].
            const Polygon cut_triangle{p[start], p[(start + 1) % 5], p[(start + 2) % 5]};
            const Polygon cut_quad{p[(start + 2) % 5], p[(start + 3) % 5], p[(start + 4) % 5], p[start]};
            const auto cut = edgeKey(p[start], p[(start + 2) % 5]);
            const auto cost = usable(cut_quad);
            if (!cost || edges.contains(cut) || new_edges.contains(cut) || (best && (*best <= *cost)))
            {
               continue;
            }
            best = cost;
            best_quad = cut_quad;
            best_triangle = cut_triangle;
            best_cut = cut;
         }
         if (!best)
         {
            return false;
         }
         quads.push_back(best_quad);
         new_edges.insert(best_cut);
         triangle = best_triangle;
      }
      for (auto f : path)
      {
         unlink(f);
      }
      removed[path.front()] = true;
      for (size_t i = 1; i < path.size(); ++i)
      {
         const auto& q = quads[i - 1];
         faces[path[i]] = {{q[0], q[1], q[2], q[3]}};
         link(path[i]);
      }
      return true;
   };

   for (uint32_t start = 0; start < faces.size(); ++start)
   {
      if (removed[start] || faces[start].quad())
      {
         continue;
      }
      // Breadth first over the quads around the triangle; each other triangle reached ends a candidate path.
      std::unordered_map<uint32_t, uint32_t> came_from{{start, none}};
      std::vector<uint32_t> layer{start};
      bool paired = false;
      for (size_t depth = 0; (depth <= longest_row) && !layer.empty() && !paired; ++depth)
      {
         std::vector<uint32_t> next_layer;
         for (auto f : layer)
         {
            for (auto other : neighbours(f))
            {
               if (!came_from.try_emplace(other, f).second)
               {
                  continue;
               }
               if (faces[other].quad())
               {
                  next_layer.push_back(other);
                  continue;
               }
               std::vector<uint32_t> path{other};
               for (auto back = f; back != none; back = came_from[back])
               {
                  path.push_back(back);
               }
               std::ranges::reverse(path);
               if (move(path))
               {
                  paired = true;
                  break;
               }
            }
            if (paired)
            {
               break;
            }
         }
         layer = std::move(next_layer);
      }
   }
   size_t index = 0;
   std::erase_if(faces, [&](const PolygonFace&) { return removed[index++]; });
}

void reverseWinding(std::vector<PolygonFace>& faces)
{
   for (auto& face : faces)
   {
      if (face.quad())
      {
         std::swap(face.corners[1], face.corners[3]);
      }
      else
      {
         face.corners = {face.corners[0], face.corners[2], face.corners[1], face.corners[1]};
      }
   }
}

/// \brief returns the normal of each triangle half of each face, as the runtime triangulation splits it.
std::array<glm::vec3, 2> halfNormals(const std::vector<glm::vec3>& positions, const PolygonFace& face)
{
   const auto& c = face.corners;
   const auto& p0 = positions[c[0]];
   return {glm::cross(positions[c[1]] - p0, positions[c[2]] - p0), glm::cross(positions[c[2]] - p0, positions[c[3]] - p0)};
}

/// \brief moves a point onto the sampled surface from further away than projectToSurface allows, and through a
/// field whose slope is far below one, as a noise displacement gives: Newton steps along the gradient, each at
/// most a third of a cell, up to `steps` of them.
std::optional<glm::vec3> projectFromFurther(const DistanceGrid& grid, glm::vec3 point, int steps)
{
   constexpr float flattest_slope = 0.05f;
   const float stride = grid.cell_size / 3.f;
   for (int step = 0; step < steps; ++step)
   {
      const auto sample = sampleGrid(grid, point);
      const auto slope = sample ? glm::length(sample->gradient) : 0.f;
      if (slope < flattest_slope)
      {
         return std::nullopt;
      }
      const auto distance = sample->value / slope;
      if (std::abs(distance) < grid.cell_size * 0.0001f)
      {
         return point;
      }
      point -= (sample->gradient / slope) * std::clamp(distance, -stride, stride);
   }
   return std::nullopt;
}

/// \brief moves each corner onto the sampled surface, unless that would turn one of its faces over. `steps` above
/// one lets corners further away reach it, as the new corners of a split lattice are (see projectFromFurther).
void projectOntoSurface(PolygonMesh& mesh, const DistanceGrid& grid, int steps)
{
   std::vector<std::vector<uint32_t>> faces_of(mesh.positions.size());
   for (uint32_t f = 0; f < mesh.faces.size(); ++f)
   {
      for (int k = 0; k < mesh.faces[f].cornerCount(); ++k)
      {
         faces_of[mesh.faces[f].corners[k]].push_back(f);
      }
   }
   for (uint32_t v = 0; v < mesh.positions.size(); ++v)
   {
      const auto target = (steps > 1) ? projectFromFurther(grid, mesh.positions[v], steps) : projectToSurface(grid, mesh.positions[v]);
      if (!target)
      {
         continue;
      }
      std::vector<std::array<glm::vec3, 2>> before;
      for (auto f : faces_of[v])
      {
         before.push_back(halfNormals(mesh.positions, mesh.faces[f]));
      }
      const auto original = mesh.positions[v];
      mesh.positions[v] = *target;
      for (size_t i = 0; i < faces_of[v].size(); ++i)
      {
         const auto& face = mesh.faces[faces_of[v][i]];
         const auto after = halfNormals(mesh.positions, face);
         if ((glm::dot(after[0], before[i][0]) <= 0.f) || (glm::dot(after[1], before[i][1]) <= 0.f) || !isWellShaped(mesh.positions, face))
         {
            mesh.positions[v] = original;
            break;
         }
      }
   }
}

/// \brief returns true if the mesh is closed, consistently wound and every face has a usable shape, as the OBJ
/// export and the runtime triangulation need.
bool isClosedSurface(const PolygonMesh& mesh)
{
   return mesh.triangulate().isWatertight() &&
          std::ranges::all_of(mesh.faces, [&](const auto& face) { return isWellShaped(mesh.positions, face); });
}

/// \brief one remesh at a given quad count: extraction, repair, winding and projection.
std::expected<PolygonMesh, std::string>
remeshOnce(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, size_t quad_count, bool subdivide)
{
   // A subdivided lattice has about four quads for each quad it starts from.
   constexpr size_t quads_per_subdivided_quad = 4;
   PolygonSoup soup;
   try
   {
      soup = extractFieldAlignedPolygons(
         surface, subdivide ? std::max<size_t>(quad_count / quads_per_subdivided_quad, 1) : quad_count, settings.crease, settings.smoothing
      );
   }
   catch (const std::exception& error)
   {
      return std::unexpected(std::string("Quad remeshing failed: ") + error.what());
   }
   weldCoincidentCorners(soup);
   removeRepeatedCorners(soup.polygons);
   if (subdivide)
   {
      splitIntoQuadsOnly(soup);
   }
   PolygonMesh mesh;
   mesh.faces = splitIntoQuadsAndTriangles(soup.positions, std::move(soup.polygons));
   mesh.positions = std::move(soup.positions);
   removeBrokenFaces(mesh.positions, mesh.faces);
   if (!closeSurface(mesh.positions, mesh.faces))
   {
      return std::unexpected("Quad remeshing left a gap it could not close.");
   }
   removeFoldedPieces(mesh.faces);
   pairTriangles(mesh.positions, mesh.faces);
   if (!closeSurface(mesh.positions, mesh.faces))
   {
      return std::unexpected("Quad remeshing left a gap it could not close.");
   }
   mesh.removeUnusedCorners();
   if (mesh.triangulate().volume() < 0)
   {
      reverseWinding(mesh.faces);
   }
   // The middle of a coarse edge can lie a few cells off a curved surface.
   constexpr int far_steps = 12;
   // Moving the corners onto the surface can still squash a face; such a spot is opened and closed again.
   constexpr int repairs = 4;
   for (int repair = 0;; ++repair)
   {
      projectOntoSurface(mesh, grid, subdivide ? far_steps : 1);
      std::vector<uint32_t> trouble;
      findTroubleCorners(mesh.positions, mesh.faces, trouble);
      if (trouble.empty() && isClosedSurface(mesh))
      {
         break;
      }
      if ((repair == repairs) || trouble.empty())
      {
         return std::unexpected("Quad remeshing did not give a closed surface.");
      }
      carveAround(trouble, mesh.faces);
      if (!closeSurface(mesh.positions, mesh.faces))
      {
         return std::unexpected("Quad remeshing left a gap it could not close.");
      }
      mesh.removeUnusedCorners();
   }
   return mesh;
}

/// \brief returns how far the faces lie from the sampled surface on average: the distance at the middle of each
/// face and of each of its edges (the corners lie on the surface already).
double surfaceDeviation(const PolygonMesh& mesh, const DistanceGrid& grid)
{
   double sum = 0.;
   size_t count = 0;
   const auto add = [&](glm::vec3 p)
   {
      if (const auto sample = sampleGrid(grid, p))
      {
         sum += std::abs(sample->value) / std::max(glm::length(sample->gradient), 0.5f);
         ++count;
      }
   };
   for (const auto& face : mesh.faces)
   {
      const int n = face.cornerCount();
      glm::vec3 centre(0.f);
      for (int k = 0; k < n; ++k)
      {
         const auto& p = mesh.positions[face.corners[k]];
         centre += p;
         add((p + mesh.positions[face.corners[(k + 1) % n]]) * 0.5f);
      }
      add(centre / static_cast<float>(n));
   }
   return count == 0 ? 0. : sum / static_cast<double>(count);
}

/// \brief returns the share of the faces that are quads.
double quadShare(const PolygonMesh& mesh)
{
   const auto quads = std::ranges::count_if(mesh.faces, [](const PolygonFace& face) { return face.quad(); });
   return mesh.faces.empty() ? 0. : static_cast<double>(quads) / static_cast<double>(mesh.faces.size());
}

/// \brief remeshes with as many quads as fit the budget. The extraction lands near the requested quad count, not
/// on it: aim a little low, then correct the count from what came out. Each attempt costs about as much as the
/// first.
std::expected<PolygonMesh, std::string>
remeshToBudget(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, bool subdivide, StopToken stop)
{
   constexpr int attempts = 3;
   constexpr double aim = 0.95;
   double quad_count = static_cast<double>(settings.budget) / 2 * aim;
   std::expected<PolygonMesh, std::string> best = std::unexpected("Budget too small for a quad mesh.");
   for (int attempt = 0; (attempt < attempts) && !stop.stopRequested(); ++attempt)
   {
      if (quad_count < 1)
      {
         break;
      }
      auto mesh = remeshOnce(surface, grid, settings, static_cast<size_t>(quad_count), subdivide);
      if (!mesh)
      {
         return mesh;
      }
      const auto used = static_cast<double>(mesh->runtimeTriangles());
      const bool fits = used <= static_cast<double>(settings.budget);
      if (fits && (!best || (used > static_cast<double>(best->runtimeTriangles()))))
      {
         best = std::move(mesh);
      }
      if (fits && (used >= static_cast<double>(settings.budget) * aim * aim))
      {
         break;
      }
      quad_count *= static_cast<double>(settings.budget) * aim / used;
   }
   return best;
}
}  // namespace

bool isWellShaped(const std::vector<glm::vec3>& positions, const PolygonFace& face)
{
   const auto& c = face.corners;
   const auto& p = positions;
   const auto across = glm::cross(p[c[2]] - p[c[0]], p[c[3]] - p[c[1]]);
   return (triangleQuality(p[c[0]], p[c[1]], p[c[2]]) > minimum_quality) &&
          (!face.quad() || (triangleQuality(p[c[0]], p[c[2]], p[c[3]]) > minimum_quality)) && (glm::dot(across, across) > 0.f);
}

std::expected<PolygonMesh, std::string>
quadRemesh(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, StopToken stop)
{
   // On a rough surface (noise, a rock) the quad lattice turns often and leaves many triangles. A lattice with a
   // quarter of the quads, each face then split into quads, gives quads only; it is tried when the first result
   // has too few, and kept if it has more and does not lie much further from the surface.
   constexpr double enough_quads = 0.9;
   constexpr double furthest_from_surface = 1.3;
   auto best = remeshToBudget(surface, grid, settings, false, stop);
   if (best && (quadShare(*best) < enough_quads) && !stop.stopRequested())
   {
      auto subdivided = remeshToBudget(surface, grid, settings, true, stop);
      if (subdivided && (quadShare(*subdivided) > quadShare(*best)) &&
          (surfaceDeviation(*subdivided, grid) <= surfaceDeviation(*best, grid) * furthest_from_surface))
      {
         best = std::move(subdivided);
      }
   }
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   return best;
}
