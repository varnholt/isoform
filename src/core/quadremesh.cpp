#include "core/quadremesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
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

int cornerCount(const PolygonFace& face)
{
   return face.quad() ? 4 : 3;
}

template <typename Visit>
void forEachEdge(const PolygonFace& face, const Visit& visit)
{
   const int n = cornerCount(face);
   for (int k = 0; k < n; ++k)
   {
      visit(face.corners[k], face.corners[(k + 1) % n]);
   }
}

/// \brief returns true if both halves of the face have a usable shape and its diagonals give a normal, as the
/// OBJ export and the runtime triangulation need.
bool isWellShaped(const std::vector<glm::vec3>& positions, const PolygonFace& face)
{
   const auto& c = face.corners;
   const auto& p = positions;
   const auto across = glm::cross(p[c[2]] - p[c[0]], p[c[3]] - p[c[1]]);
   return (triangleQuality(p[c[0]], p[c[1]], p[c[2]]) > minimum_quality) &&
          (!face.quad() || (triangleQuality(p[c[0]], p[c[2]], p[c[3]]) > minimum_quality)) && (glm::dot(across, across) > 0.f);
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
      const int n = cornerCount(*face);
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

/// \brief removes every triangle without area left by the extraction or the hole filling. Returns false if one
/// has no face across its long edge.
bool removeFlatTriangles(const std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces)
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
      if (rounds-- == 0)
      {
         return false;
      }
      const Polygon triangle(flat->corners.begin(), flat->corners.begin() + 3);
      faces.erase(flat);
      if (!removeFlatTriangle(positions, triangle, faces))
      {
         return false;
      }
   }
   return true;
}

/// \brief closes one simple hole, given as its corners in the winding the new faces need: a quad for four
/// corners, otherwise triangles, each time cutting off the best shaped corner whose new edge is not an edge of
/// the surface already. `edges` holds every undirected edge and gains the new ones. Returns false if no corner
/// can be cut.
bool fillHole(const std::vector<glm::vec3>& positions, Polygon hole, std::unordered_set<uint64_t>& edges, std::vector<PolygonFace>& faces)
{
   if (hole.size() < 3)
   {
      return hole.empty();
   }
   if ((hole.size() == 4) && !edges.contains(edgeKey(hole[0], hole[2])) && !edges.contains(edgeKey(hole[1], hole[3])) &&
       (worstTriangleQuality(positions, {{hole[0], hole[1], hole[2]}, {hole[0], hole[2], hole[3]}}) > minimum_quality))
   {
      faces.push_back({{hole[0], hole[1], hole[2], hole[3]}});
      return true;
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
         return false;
      }
      const auto before = hole[(*best + n - 1) % n], after = hole[(*best + 1) % n];
      faces.push_back(triangleFace(before, hole[*best], after));
      edges.insert(edgeKey(before, after));
      hole.erase(hole.begin() + static_cast<std::ptrdiff_t>(*best));
   }
   faces.push_back(triangleFace(hole[0], hole[1], hole[2]));
   return true;
}

/// \brief finds the open loops of edges that only one face uses and closes each one. Returns false if a loop
/// cannot be followed back to its start or closed without doubling an edge.
bool fillHoles(const std::vector<glm::vec3>& positions, std::vector<PolygonFace>& faces)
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
            return false;
         }
      }
      for (auto& hole : splitAtRepeatedCorners(std::move(loop)))
      {
         if (!fillHole(positions, std::move(hole), undirected, faces))
         {
            return false;
         }
      }
   }
   return true;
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

/// \brief moves each corner onto the sampled surface, unless that would turn one of its faces over.
void projectOntoSurface(PolygonMesh& mesh, const DistanceGrid& grid)
{
   std::vector<std::vector<uint32_t>> faces_of(mesh.positions.size());
   for (uint32_t f = 0; f < mesh.faces.size(); ++f)
   {
      for (int k = 0; k < cornerCount(mesh.faces[f]); ++k)
      {
         faces_of[mesh.faces[f].corners[k]].push_back(f);
      }
   }
   for (uint32_t v = 0; v < mesh.positions.size(); ++v)
   {
      const auto target = projectToSurface(grid, mesh.positions[v]);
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

/// \brief drops corners no face uses and renumbers the rest.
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

size_t runtimeTriangles(const PolygonMesh& mesh)
{
   return mesh.faces.size() + std::ranges::count_if(mesh.faces, [](const auto& face) { return face.quad(); });
}

/// \brief one remesh at a given quad count: extraction, repair, winding and projection.
std::expected<PolygonMesh, std::string>
remeshOnce(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, size_t quad_count)
{
   PolygonSoup soup;
   try
   {
      soup = extractFieldAlignedPolygons(surface, quad_count, settings.crease, settings.smoothing);
   }
   catch (const std::exception& error)
   {
      return std::unexpected(std::string("Quad remeshing failed: ") + error.what());
   }
   weldCoincidentCorners(soup);
   removeRepeatedCorners(soup.polygons);
   PolygonMesh mesh;
   mesh.faces = splitIntoQuadsAndTriangles(soup.positions, std::move(soup.polygons));
   mesh.positions = std::move(soup.positions);
   removeBrokenFaces(mesh.positions, mesh.faces);
   if (!fillHoles(mesh.positions, mesh.faces) || !removeFlatTriangles(mesh.positions, mesh.faces))
   {
      return std::unexpected("Quad remeshing left a gap it could not close.");
   }
   removeFoldedPieces(mesh.faces);
   chooseFreeDiagonals(mesh.faces);
   removeUnusedCorners(mesh);
   if (mesh.triangulate().volume() < 0)
   {
      reverseWinding(mesh.faces);
   }
   projectOntoSurface(mesh, grid);
   const auto triangles = mesh.triangulate();
   if (!triangles.isWatertight() || !std::ranges::all_of(mesh.faces, [&](const auto& face) { return isWellShaped(mesh.positions, face); }))
   {
      return std::unexpected("Quad remeshing did not give a closed surface.");
   }
   return mesh;
}
}  // namespace

std::expected<PolygonMesh, std::string>
quadRemesh(const Mesh& surface, const DistanceGrid& grid, const QuadRemeshSettings& settings, StopToken stop)
{
   // The extraction lands near the requested quad count, not on it: aim a little low, then correct the count
   // from what came out. Each attempt costs about as much as the first.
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
      auto mesh = remeshOnce(surface, grid, settings, static_cast<size_t>(quad_count));
      if (!mesh)
      {
         return mesh;
      }
      const auto used = static_cast<double>(runtimeTriangles(*mesh));
      const bool fits = used <= static_cast<double>(settings.budget);
      if (fits && (!best || (used > static_cast<double>(runtimeTriangles(*best)))))
      {
         best = std::move(mesh);
      }
      if (fits && (used >= static_cast<double>(settings.budget) * aim * aim))
      {
         break;
      }
      quad_count *= static_cast<double>(settings.budget) * aim / used;
   }
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   return best;
}
