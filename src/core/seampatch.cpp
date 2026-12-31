#include "core/seampatch.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <deque>
#include <limits>
#include <numbers>
#include <set>

namespace seamproto
{
Edge undirected(uint32_t a, uint32_t b)
{
   return {std::min(a, b), std::max(a, b)};
}

void reverseFace(PolygonFace& face)
{
   // Quads only: keeps the diagonal between corners 0 and 2.
   std::swap(face.corners[1], face.corners[3]);
}

void orientConsistently(PolygonMesh& mesh)
{
   std::map<Edge, std::vector<std::size_t>> facesByEdge;
   for (std::size_t f = 0; f < mesh.faces.size(); ++f)
   {
      for (int i = 0; i < 4; ++i)
      {
         facesByEdge[undirected(mesh.faces[f].corners[i], mesh.faces[f].corners[(i + 1) % 4])].push_back(f);
      }
   }

   std::vector<bool> visited(mesh.faces.size(), false);
   for (std::size_t seed = 0; seed < mesh.faces.size(); ++seed)
   {
      if (visited[seed])
      {
         continue;
      }
      visited[seed] = true;
      std::deque<std::size_t> queue{seed};
      while (!queue.empty())
      {
         const auto f = queue.front();
         queue.pop_front();
         for (int i = 0; i < 4; ++i)
         {
            const auto from = mesh.faces[f].corners[i];
            const auto to = mesh.faces[f].corners[(i + 1) % 4];
            for (const auto g : facesByEdge[undirected(from, to)])
            {
               if (visited[g])
               {
                  continue;
               }
               visited[g] = true;
               // A neighbour that walks the shared edge the same way as f must be turned round.
               for (int j = 0; j < 4; ++j)
               {
                  if (mesh.faces[g].corners[j] == from && mesh.faces[g].corners[(j + 1) % 4] == to)
                  {
                     reverseFace(mesh.faces[g]);
                     break;
                  }
               }
               queue.push_back(g);
            }
         }
      }
   }

   double volume = 0.0;
   for (const auto& face : mesh.faces)
   {
      const auto& a = mesh.positions[face.corners[0]];
      for (int i = 1; i + 1 < 4; ++i)
      {
         const auto& b = mesh.positions[face.corners[i]];
         const auto& c = mesh.positions[face.corners[i + 1]];
         volume += glm::dot(a, glm::cross(b, c));
      }
   }
   if (volume < 0.0)
   {
      for (auto& face : mesh.faces)
      {
         reverseFace(face);
      }
   }
}

int segmentsFor(float length, float target)
{
   return std::max(1, static_cast<int>(std::lround(length / target)));
}

namespace
{
/// \brief the length below which a move no longer matters for a patch.
float settledMove(const Patch& patch)
{
   constexpr float shareOfPatchSize = 1.0e-5f;
   glm::vec3 low = patch.positions.front();
   glm::vec3 high = low;
   for (const auto& p : patch.positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   return shareOfPatchSize * glm::distance(low, high);
}
}  // namespace

void spreadOut(Patch& patch, const FlatMap& map)
{
   constexpr double solvedShare = 1.0e-20;  // of the squared error at the start

   const std::size_t count = patch.positions.size();
   std::vector<std::vector<uint32_t>> neighbours(count);
   for (const auto& quad : patch.quads)
   {
      for (int i = 0; i < 4; ++i)
      {
         neighbours[quad[i]].push_back(quad[(i + 1) % 4]);
         neighbours[quad[i]].push_back(quad[(i + 3) % 4]);
      }
   }

   // How far each free vertex pulls away from its neighbours; pinned vertices never move, so theirs stays zero.
   using Values = std::vector<glm::dvec3>;
   const auto pull = [&](const Values& at)
   {
      Values result(count, glm::dvec3{0.0});
      for (std::size_t v = 0; v < count; ++v)
      {
         if (!patch.pinned[v])
         {
            for (const auto neighbour : neighbours[v])
            {
               result[v] += at[v] - at[neighbour];
            }
         }
      }
      return result;
   };
   // The three coordinates are independent equations, solved side by side.
   const auto product = [&](const Values& a, const Values& b)
   {
      glm::dvec3 sum{0.0};
      for (std::size_t v = 0; v < count; ++v)
      {
         sum += a[v] * b[v];
      }
      return sum;
   };
   const auto ratio = [](glm::dvec3 a, glm::dvec3 b)
   { return glm::dvec3{b.x > 0.0 ? a.x / b.x : 0.0, b.y > 0.0 ? a.y / b.y : 0.0, b.z > 0.0 ? a.z / b.z : 0.0}; };

   Values position(count);
   for (std::size_t v = 0; v < count; ++v)
   {
      position[v] = map.toMap(patch.positions[v]);
   }
   Values residual = pull(position);
   for (auto& r : residual)
   {
      r = -r;
   }
   Values direction = residual;
   glm::dvec3 error = product(residual, residual);
   const double solved = solvedShare * (error.x + error.y + error.z);
   for (std::size_t step = 0; (step < count) && (error.x + error.y + error.z > solved); ++step)
   {
      const Values change = pull(direction);
      const glm::dvec3 length = ratio(error, product(direction, change));
      for (std::size_t v = 0; v < count; ++v)
      {
         position[v] += length * direction[v];
         residual[v] -= length * change[v];
      }
      const glm::dvec3 remaining = product(residual, residual);
      const glm::dvec3 keep = ratio(remaining, error);
      for (std::size_t v = 0; v < count; ++v)
      {
         direction[v] = residual[v] + keep * direction[v];
      }
      error = remaining;
   }

   for (std::size_t v = 0; v < count; ++v)
   {
      if (!patch.pinned[v])
      {
         patch.positions[v] = map.fromMap(glm::vec3(position[v]));
      }
   }
}

float worstCornerShape(const Patch& patch, const std::array<uint32_t, 4>& quad)
{
   const auto corner = [&](int i) { return patch.positions[quad[i % 4]]; };
   const glm::vec3 normal = glm::cross(corner(2) - corner(0), corner(3) - corner(1));
   float worst = 1.0f;
   for (int i = 0; i < 4; ++i)
   {
      const glm::vec3 next = corner(i + 1) - corner(i);
      const glm::vec3 previous = corner(i + 3) - corner(i);
      const float scale = 0.5f * (glm::dot(next, next) + glm::dot(previous, previous)) * glm::length(normal);
      worst = std::min(worst, scale > 0.0f ? glm::dot(glm::cross(next, previous), normal) / scale : -1.0f);
   }
   return worst;
}

float worstCornerShape(const Patch& patch)
{
   float worst = 1.0f;
   for (const auto& quad : patch.quads)
   {
      worst = std::min(worst, worstCornerShape(patch, quad));
   }
   return worst;
}

namespace
{
constexpr float worstAllowedShape = 0.35f;  // a corner of 20 degrees, or sides of one to five and a half

/// \brief the corners of the quads that meet in each vertex of a patch.
class VertexCorners
{
public:
   explicit VertexCorners(const Patch& patch) : _patch(patch), _quadsAround(patch.positions.size())
   {
      for (std::size_t q = 0; q < patch.quads.size(); ++q)
      {
         for (const auto v : patch.quads[q])
         {
            _quadsAround[v].push_back(q);
         }
      }
   }

   const std::vector<std::size_t>& quadsAround(std::size_t vertex) const
   {
      return _quadsAround[vertex];
   }

   float worstAround(std::size_t vertex) const
   {
      float worst = 1.0f;
      for (const auto q : _quadsAround[vertex])
      {
         worst = std::min(worst, worstCornerShape(_patch, _patch.quads[q]));
      }
      return worst;
   }

private:
   const Patch& _patch;
   std::vector<std::vector<std::size_t>> _quadsAround;
};
}  // namespace

void squareUp(Patch& patch, const Surface& ontoSurface)
{
   constexpr int maxSweeps = 2000;
   constexpr float ownSizeShare = 0.5f;

   const VertexCorners corners(patch);

   const float settled = settledMove(patch);
   float largestMove = settled;
   std::vector<glm::vec3> halfDiagonals(patch.quads.size());
   for (int sweep = 0; (sweep < maxSweeps) && (largestMove >= settled); ++sweep)
   {
      // The best square's first half diagonal, seen from the quad's middle; the second one is a quarter turn further.
      std::vector<glm::vec3> normals(patch.quads.size());
      float averageSize = 0.0f;
      for (std::size_t q = 0; q < patch.quads.size(); ++q)
      {
         const auto& quad = patch.quads[q];
         const glm::vec3 first = 0.5f * (patch.positions[quad[0]] - patch.positions[quad[2]]);
         const glm::vec3 second = 0.5f * (patch.positions[quad[1]] - patch.positions[quad[3]]);
         normals[q] = glm::normalize(glm::cross(first, second));
         halfDiagonals[q] = 0.5f * (first + glm::cross(second, normals[q]));
         averageSize += glm::length(halfDiagonals[q]) / static_cast<float>(patch.quads.size());
      }

      std::vector<glm::vec3> wanted(patch.positions.size(), glm::vec3{0.0f});
      for (std::size_t q = 0; q < patch.quads.size(); ++q)
      {
         const auto& quad = patch.quads[q];
         const glm::vec3 middle =
            0.25f * (patch.positions[quad[0]] + patch.positions[quad[1]] + patch.positions[quad[2]] + patch.positions[quad[3]]);
         const float ownSize = glm::length(halfDiagonals[q]);
         const glm::vec3 first = halfDiagonals[q] * (glm::mix(averageSize, ownSize, ownSizeShare) / ownSize);
         const glm::vec3 second = glm::cross(normals[q], first);
         wanted[quad[0]] += middle + first;
         wanted[quad[1]] += middle + second;
         wanted[quad[2]] += middle - first;
         wanted[quad[3]] += middle - second;
      }

      largestMove = 0.0f;
      for (std::size_t v = 0; v < patch.positions.size(); ++v)
      {
         if (!patch.pinned[v])
         {
            const glm::vec3 before = patch.positions[v];
            const float worstBefore = corners.worstAround(v);
            patch.positions[v] = ontoSurface(wanted[v] / static_cast<float>(corners.quadsAround(v).size()));
            if (corners.worstAround(v) < std::min(worstBefore, worstAllowedShape))
            {
               patch.positions[v] = before;
            }
            largestMove = std::max(largestMove, glm::distance(before, patch.positions[v]));
         }
      }
   }
}

void mendWorstCorners(Patch& patch, const Surface& ontoSurface)
{
   constexpr int maxSweeps = 200;
   constexpr int directions = 8;
   constexpr float clearGain = 1.0e-3f;
   constexpr std::array<float, 4> steps{0.4f, 0.2f, 0.1f, 0.03f};  // of the longest edge at the vertex

   const VertexCorners corners(patch);
   bool isMoving = true;
   for (int sweep = 0; (sweep < maxSweeps) && isMoving; ++sweep)
   {
      isMoving = false;
      for (std::size_t v = 0; v < patch.positions.size(); ++v)
      {
         float best = patch.pinned[v] ? worstAllowedShape : corners.worstAround(v);
         if (best >= worstAllowedShape)
         {
            continue;
         }
         glm::vec3 normal{0.0f};
         float reach = 0.0f;
         for (const auto q : corners.quadsAround(v))
         {
            const auto& quad = patch.quads[q];
            normal += glm::cross(patch.positions[quad[2]] - patch.positions[quad[0]], patch.positions[quad[3]] - patch.positions[quad[1]]);
            for (const auto neighbour : quad)
            {
               reach = std::max(reach, glm::distance(patch.positions[v], patch.positions[neighbour]));
            }
         }
         if (glm::dot(normal, normal) <= 0.0f)
         {
            continue;
         }
         const auto plane = planeAcross(glm::normalize(normal));
         const glm::vec3 before = patch.positions[v];
         glm::vec3 bestPlace = before;
         for (const float step : steps)
         {
            for (int d = 0; d < directions; ++d)
            {
               const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(d) / static_cast<float>(directions);
               patch.positions[v] = ontoSurface(before + step * reach * (std::cos(angle) * plane[0] + std::sin(angle) * plane[1]));
               const float shape = corners.worstAround(v);
               if (shape > best + clearGain)
               {
                  best = shape;
                  bestPlace = patch.positions[v];
                  isMoving = true;
               }
            }
         }
         patch.positions[v] = bestPlace;
      }
   }
}

void append(Builder& build, int part, const Patch& patch)
{
   std::vector<uint32_t> welded;
   welded.reserve(patch.positions.size());
   for (const auto& p : patch.positions)
   {
      welded.push_back(build.vertex(p));
   }
   for (const auto& quad : patch.quads)
   {
      build.quad(part, welded[quad[0]], welded[quad[1]], welded[quad[2]], welded[quad[3]]);
   }
}

float loopLength(const std::vector<glm::vec3>& loop)
{
   float length = 0.0f;
   for (std::size_t k = 0; k < loop.size(); ++k)
   {
      length += glm::distance(loop[k], loop[(k + 1) % loop.size()]);
   }
   return length;
}

glm::vec3 loopCentre(const std::vector<glm::vec3>& loop)
{
   glm::vec3 sum{0.0f};
   for (const auto& p : loop)
   {
      sum += p;
   }
   return sum / static_cast<float>(loop.size());
}

std::vector<glm::ivec2> windowLoop(glm::ivec2 low, glm::ivec2 size)
{
   std::vector<glm::ivec2> loop;
   const glm::ivec2 high = low + size;
   for (int x = low.x; x < high.x; ++x)
   {
      loop.emplace_back(x, low.y);
   }
   for (int y = low.y; y < high.y; ++y)
   {
      loop.emplace_back(high.x, y);
   }
   for (int x = high.x; x > low.x; --x)
   {
      loop.emplace_back(x, high.y);
   }
   for (int y = high.y; y > low.y; --y)
   {
      loop.emplace_back(low.x, y);
   }
   return loop;
}

Window fitWindow(const std::vector<glm::vec2>& loop)
{
   constexpr float clearlyBetter = 1.001f;  // keeps rounding errors from choosing between equally good windows

   glm::vec2 middle{0.0f};
   for (const auto& p : loop)
   {
      middle += p / static_cast<float>(loop.size());
   }

   Window best;
   float bestMatch = 0.0f;
   const int halfOutline = static_cast<int>(loop.size()) / 2;
   for (int shortSide = halfOutline / 2; shortSide >= 1; --shortSide)
   {
      // The longer proportions along y are the same windows with another start.
      const glm::ivec2 size{halfOutline - shortSide, shortSide};
      const auto outline = windowLoop({0, 0}, size);
      const glm::vec2 centre = 0.5f * glm::vec2(size);
      float spread = 0.0f;
      for (const auto& corner : outline)
      {
         spread += glm::dot(glm::vec2(corner) - centre, glm::vec2(corner) - centre);
      }
      for (std::size_t start = 0; start < loop.size(); ++start)
      {
         // The sum's direction is the best rotation of the window, its length says how well the shapes agree.
         glm::vec2 agreement{0.0f};
         for (std::size_t k = 0; k < loop.size(); ++k)
         {
            const glm::vec2 p = loop[(start + k) % loop.size()] - middle;
            const glm::vec2 w = glm::vec2(outline[k]) - centre;
            agreement += glm::vec2{p.x * w.x + p.y * w.y, p.y * w.x - p.x * w.y};
         }
         const float match = glm::length(agreement) / std::sqrt(spread);
         if (match > bestMatch * clearlyBetter)
         {
            bestMatch = match;
            best = Window{size, start, glm::normalize(agreement)};
         }
      }
   }
   return best;
}

std::array<glm::vec3, 2> planeAcross(glm::vec3 normal)
{
   const glm::vec3 other = std::abs(normal.y) < 0.9f ? glm::vec3{0.0f, 1.0f, 0.0f} : glm::vec3{0.0f, 0.0f, 1.0f};
   const glm::vec3 u = glm::normalize(glm::cross(other, normal));
   return {u, glm::cross(normal, u)};
}

int cellsAroundWindow(int wantedCells, int windowCells)
{
   const int margin = std::max(1, static_cast<int>(std::lround(0.5 * (wantedCells - windowCells))));
   return windowCells + 2 * margin;
}

Patch latticeAroundHole(glm::ivec2 cells, glm::ivec2 windowSize, const std::vector<glm::vec3>& hole, const LatticePoint& latticePoint)
{
   Patch patch;
   const glm::ivec2 low = (cells - windowSize) / 2;
   const glm::ivec2 high = low + windowSize;

   std::map<std::pair<int, int>, uint32_t> vertices;
   const auto window = windowLoop(low, windowSize);
   for (std::size_t k = 0; k < hole.size(); ++k)
   {
      vertices[{window[k].x, window[k].y}] = patch.add(hole[k], true);
   }
   for (int i = 0; i <= cells.x; ++i)
   {
      for (int j = 0; j <= cells.y; ++j)
      {
         const bool inWindow = (i >= low.x) && (i <= high.x) && (j >= low.y) && (j <= high.y);
         if (!inWindow)
         {
            const bool onOutline = (i == 0) || (j == 0) || (i == cells.x) || (j == cells.y);
            vertices[{i, j}] = patch.add(latticePoint(i, j), onOutline);
         }
      }
   }
   for (int i = 0; i < cells.x; ++i)
   {
      for (int j = 0; j < cells.y; ++j)
      {
         const bool inWindow = (i >= low.x) && (i < high.x) && (j >= low.y) && (j < high.y);
         if (!inWindow)
         {
            patch.quads.push_back({vertices[{i, j}], vertices[{i + 1, j}], vertices[{i + 1, j + 1}], vertices[{i, j + 1}]});
         }
      }
   }

   return patch;
}

std::vector<uint32_t> addLoop(Patch& patch, const std::vector<glm::vec3>& points)
{
   std::vector<uint32_t> loop;
   for (const auto& p : points)
   {
      loop.push_back(patch.add(p, true));
   }
   return loop;
}

void addBand(Patch& patch, const std::vector<uint32_t>& outer, const std::vector<uint32_t>& inner)
{
   for (std::size_t k = 0; k < outer.size(); ++k)
   {
      const std::size_t next = (k + 1) % outer.size();
      patch.quads.push_back({outer[k], outer[next], inner[next], inner[k]});
   }
}

namespace
{
glm::vec3 middleOf(const Patch& patch, const std::vector<uint32_t>& loop)
{
   glm::vec3 middle{0.0f};
   for (const auto v : loop)
   {
      middle += patch.positions[v] / static_cast<float>(loop.size());
   }
   return middle;
}
}  // namespace

std::vector<glm::ivec2> pathAroundWindow(const Window& window)
{
   auto path = windowLoop({0, 0}, window.size);
   std::rotate(path.begin(), path.end() - static_cast<std::ptrdiff_t>(window.start), path.end());
   return path;
}

std::vector<glm::ivec2> pathWithTurns(const std::vector<int>& turnAtPoint)
{
   std::vector<glm::ivec2> path;
   std::set<std::pair<int, int>> visited;
   glm::ivec2 here{0};
   glm::ivec2 step{1, 0};
   for (const int turns : turnAtPoint)
   {
      for (int quarter = 0; quarter < std::abs(turns); ++quarter)
      {
         step = turns > 0 ? glm::ivec2{-step.y, step.x} : glm::ivec2{step.y, -step.x};
      }
      if (!visited.emplace(here.x, here.y).second)
      {
         return {};
      }
      path.push_back(here);
      here += step;
   }
   return here == glm::ivec2{0} ? path : std::vector<glm::ivec2>{};
}

namespace
{
struct LowerCorner
{
   bool operator()(glm::ivec2 a, glm::ivec2 b) const
   {
      return std::pair{a.y, a.x} < std::pair{b.y, b.x};
   }
};
using LatticeSet = std::set<glm::ivec2, LowerCorner>;

/// \brief the lowest corners of the cells that lie inside an odd number of paths.
std::vector<glm::ivec2> cellsInside(const std::vector<std::vector<glm::ivec2>>& paths)
{
   // Going along a row, every upward or downward step of a path is a wall between inside and outside.
   std::map<int, std::vector<int>> wallsByRow;
   for (const auto& path : paths)
   {
      for (std::size_t k = 0; k < path.size(); ++k)
      {
         const glm::ivec2 next = path[(k + 1) % path.size()];
         if (path[k].x == next.x)
         {
            wallsByRow[std::min(path[k].y, next.y)].push_back(next.x);
         }
      }
   }
   std::vector<glm::ivec2> cells;
   for (auto& [y, walls] : wallsByRow)
   {
      std::ranges::sort(walls);
      for (std::size_t w = 0; w + 1 < walls.size(); w += 2)
      {
         for (int x = walls[w]; x < walls[w + 1]; ++x)
         {
            cells.emplace_back(x, y);
         }
      }
   }
   return cells;
}

LatticeSet cornersOf(const std::vector<glm::ivec2>& cells)
{
   LatticeSet corners;
   for (const auto& cell : cells)
   {
      corners.insert({cell, cell + glm::ivec2{1, 0}, cell + glm::ivec2{0, 1}, cell + glm::ivec2{1, 1}});
   }
   return corners;
}

std::vector<glm::ivec2> movedBy(std::vector<glm::ivec2> path, glm::ivec2 offset)
{
   for (auto& p : path)
   {
      p += offset;
   }
   return path;
}

template <typename Points>
glm::vec2 averageOf(const Points& points)
{
   glm::vec2 sum{0.0f};
   for (const auto& p : points)
   {
      sum += glm::vec2(p);
   }
   return sum / static_cast<float>(points.size());
}

/// \brief every path a hole could take on the lattice.
std::vector<std::vector<glm::ivec2>> pathsForHole(const HoleShape& hole)
{
   std::vector<std::vector<glm::ivec2>> paths;
   if (!hole.ownPath.empty())
   {
      auto path = hole.ownPath;
      for (int quarter = 0; quarter < 4; ++quarter)
      {
         paths.push_back(path);
         for (auto& p : path)
         {
            p = {-p.y, p.x};
         }
      }
      return paths;
   }
   const int halfOutline = static_cast<int>(hole.loop.size()) / 2;
   for (int width = 1; width < halfOutline; ++width)
   {
      for (std::size_t start = 0; start < hole.loop.size(); ++start)
      {
         paths.push_back(pathAroundWindow({{width, halfOutline - width}, start}));
      }
   }
   return paths;
}

/// \brief the path that agrees best with the shape of a hole, without turning it.
std::vector<glm::ivec2> bestPathForHole(const HoleShape& hole)
{
   const glm::vec2 holeMiddle = averageOf(hole.loop);
   std::vector<glm::ivec2> best;
   float bestMatch = -std::numeric_limits<float>::max();
   for (auto& path : pathsForHole(hole))
   {
      const glm::vec2 pathMiddle = averageOf(path);
      float agreement = 0.0f;
      float spread = 0.0f;
      for (std::size_t k = 0; k < path.size(); ++k)
      {
         const glm::vec2 corner = glm::vec2(path[k]) - pathMiddle;
         agreement += glm::dot(hole.loop[k] - holeMiddle, corner);
         spread += glm::dot(corner, corner);
      }
      if (agreement / std::sqrt(spread) > bestMatch)
      {
         bestMatch = agreement / std::sqrt(spread);
         best = std::move(path);
      }
   }
   return best;
}
}  // namespace

void fillLoopWithLattice(Patch& patch, const std::vector<LatticeLoop>& loops)
{
   std::map<glm::ivec2, uint32_t, LowerCorner> lattice;
   std::vector<std::vector<glm::ivec2>> paths;
   for (const auto& loop : loops)
   {
      for (std::size_t k = 0; k < loop.path.size(); ++k)
      {
         lattice[loop.path[k]] = loop.vertices[k];
      }
      paths.push_back(loop.path);
   }

   const glm::vec3 middle = middleOf(patch, loops.front().vertices);
   const auto vertexAt = [&](glm::ivec2 corner)
   {
      const auto found = lattice.find(corner);
      return found != lattice.end() ? found->second : lattice[corner] = patch.add(middle, false);
   };
   for (const auto& cell : cellsInside(paths))
   {
      const std::array<uint32_t, 4> quad{
         vertexAt(cell), vertexAt(cell + glm::ivec2{1, 0}), vertexAt(cell + glm::ivec2{1, 1}), vertexAt(cell + glm::ivec2{0, 1})
      };
      patch.quads.push_back(quad);
   }
}

std::vector<std::vector<glm::ivec2>> placeHoles(const std::vector<glm::ivec2>& outline, const std::vector<HoleShape>& holes)
{
   LatticeSet room = cornersOf(cellsInside({outline}));
   for (const auto& p : outline)
   {
      room.erase(p);
   }

   std::vector<std::vector<glm::ivec2>> placed;
   for (const auto& hole : holes)
   {
      const auto path = bestPathForHole(hole);
      const LatticeSet covered = cornersOf(cellsInside({path}));
      const glm::vec2 wantedOffset = averageOf(hole.loop) - averageOf(path);
      const auto fitsAt = [&](glm::ivec2 offset)
      { return std::ranges::all_of(covered, [&](glm::ivec2 corner) { return room.contains(corner + offset); }); };

      float smallestShift = std::numeric_limits<float>::max();
      glm::ivec2 bestOffset{0};
      for (const auto& corner : room)
      {
         const glm::ivec2 offset = corner - *covered.begin();
         const float shift = glm::distance(glm::vec2(offset), wantedOffset);
         if ((shift < smallestShift) && fitsAt(offset))
         {
            smallestShift = shift;
            bestOffset = offset;
         }
      }
      if (smallestShift == std::numeric_limits<float>::max())
      {
         return {};
      }
      for (const auto& corner : covered)
      {
         room.erase(corner + bestOffset);
      }
      placed.push_back(movedBy(path, bestOffset));
   }
   return placed;
}

void fillLoop(Patch& patch, const std::vector<uint32_t>& loop, const Window& core, int extraRings)
{
   // A circle around a square lattice of that side is 4 * side / pi edges wide: the rings fill the difference. A long lattice
   // stands for a slim region, where only the short side has a difference to fill.
   constexpr double ringsPerSide = 0.5 * (4.0 / std::numbers::pi - 1.0);
   const int rings = extraRings + std::max(1, static_cast<int>(std::lround(ringsPerSide * std::min(core.size.x, core.size.y))));

   const glm::vec3 middle = middleOf(patch, loop);
   std::vector<uint32_t> outer;
   for (std::size_t k = 0; k < loop.size(); ++k)
   {
      outer.push_back(loop[(core.start + k) % loop.size()]);
   }
   for (int ring = 1; ring < rings; ++ring)
   {
      std::vector<uint32_t> inner;
      for (std::size_t k = 0; k < loop.size(); ++k)
      {
         inner.push_back(patch.add(middle, false));
      }
      addBand(patch, outer, inner);
      outer = inner;
   }

   std::map<std::pair<int, int>, uint32_t> lattice;
   for (int i = 0; i <= core.size.x; ++i)
   {
      for (int j = 0; j <= core.size.y; ++j)
      {
         lattice[{i, j}] = patch.add(middle, false);
      }
   }
   for (int i = 0; i < core.size.x; ++i)
   {
      for (int j = 0; j < core.size.y; ++j)
      {
         patch.quads.push_back({lattice[{i, j}], lattice[{i + 1, j}], lattice[{i + 1, j + 1}], lattice[{i, j + 1}]});
      }
   }
   std::vector<uint32_t> latticeOutline;
   for (const auto& corner : windowLoop({0, 0}, core.size))
   {
      latticeOutline.push_back(lattice[{corner.x, corner.y}]);
   }
   addBand(patch, outer, latticeOutline);
}

int ringsForBulge(float radius, const std::vector<glm::vec3>& loop, float regionShare)
{
   // Taken as round: the region reaches this far from its middle, and a disc on the far side with the loop's length this far.
   const float regionAngle = std::acos(std::clamp(1.0f - 2.0f * regionShare, -1.0f, 1.0f));
   const float discAngle = std::asin(std::min(1.0f, loopLength(loop) / (2.0f * std::numbers::pi_v<float> * radius)));
   if (regionAngle <= discAngle)
   {
      return 0;
   }
   // Square quads have the same size everywhere on a map that keeps angles and unrolls the rings into rows.
   const float height = std::log(std::tan(0.5f * regionAngle) / std::tan(0.5f * discAngle));
   return static_cast<int>(std::lround(height * static_cast<float>(loop.size()) / (2.0f * std::numbers::pi_v<float>)));
}
}  // namespace seamproto
