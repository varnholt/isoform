#include "core/seamproto.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace seamproto
{
namespace
{
/// \brief collects the vertices and faces of a layout, welding vertices that share a position.
class Builder
{
public:
   explicit Builder(Layout& layout) : _layout(layout)
   {
   }

   uint32_t vertex(glm::vec3 p)
   {
      const auto key = std::make_tuple(std::llround(p.x * 1.0e4), std::llround(p.y * 1.0e4), std::llround(p.z * 1.0e4));
      const auto found = _index.find(key);
      if (found != _index.end())
      {
         return found->second;
      }
      const auto index = static_cast<uint32_t>(_layout.mesh.positions.size());
      _layout.mesh.positions.push_back(p);
      _index.emplace(key, index);
      return index;
   }

   void quad(int part, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
   {
      _layout.mesh.faces.push_back(PolygonFace{{a, b, c, d}});
      _layout.facePart.push_back(part);
   }

private:
   Layout& _layout;
   std::map<std::tuple<long long, long long, long long>, uint32_t> _index;
};

using Edge = std::pair<uint32_t, uint32_t>;

Edge undirected(uint32_t a, uint32_t b)
{
   return {std::min(a, b), std::max(a, b)};
}

void reverseFace(PolygonFace& face)
{
   // Quads only: keeps the diagonal between corners 0 and 2.
   std::swap(face.corners[1], face.corners[3]);
}

/// \brief turns every face the same way round, so that each edge is walked once in each direction, and makes the
/// surface point outward by its enclosed volume.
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

using Surface = std::function<glm::vec3(glm::vec3)>;      //!< moves a point onto the surface a part lies on
using LatticePoint = std::function<glm::vec3(int, int)>;  //!< the position of a vertex of a square lattice

/// \brief a flat map of the surface a part lies on.
struct FlatMap
{
   Surface toMap;
   Surface fromMap;
};

/// \brief the quads of one region of a part, before they are welded to the rest.
struct Patch
{
   std::vector<glm::vec3> positions;
   std::vector<bool> pinned;  //!< vertices on a seam or on an outline, which must not move
   std::vector<std::array<uint32_t, 4>> quads;

   uint32_t add(glm::vec3 position, bool isPinned)
   {
      positions.push_back(position);
      pinned.push_back(isPinned);
      return static_cast<uint32_t>(positions.size() - 1);
   }
};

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

/// \brief places every free vertex in the middle of its neighbours on a flat map.
///
/// This untangles a patch from any start: inside an outline that is convex on the map, no quad can fold there. That only
/// holds for the exact solution, so the equations are solved by conjugate gradients instead of by repeated averaging. The
/// result crowds the quads around a small hole, which squareUp() evens out.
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

/// \brief how far the worst corner of a quad is from square: 1 for a square, 0 for a flat or endlessly thin corner, negative
/// for a fold.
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

/// \brief pulls every quad toward the square that fits it best, with a size between its own and the patch's average.
///
/// A free vertex moves to the average of the places its quads want it at, unless that would make a
/// corner too flat or too thin: then it stays, so no fold can appear.
void squareUp(Patch& patch, const Surface& ontoSurface)
{
   constexpr int maxSweeps = 2000;
   constexpr float ownSizeShare = 0.5f;
   constexpr float worstAllowedShape = 0.35f;  // a corner of 20 degrees, or sides of one to five and a half

   std::vector<std::vector<std::size_t>> quadsAround(patch.positions.size());
   for (std::size_t q = 0; q < patch.quads.size(); ++q)
   {
      for (const auto v : patch.quads[q])
      {
         quadsAround[v].push_back(q);
      }
   }
   const auto worstCornerAround = [&](std::size_t v)
   {
      float worst = 1.0f;
      for (const auto q : quadsAround[v])
      {
         worst = std::min(worst, worstCornerShape(patch, patch.quads[q]));
      }
      return worst;
   };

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
            const float worstBefore = worstCornerAround(v);
            patch.positions[v] = ontoSurface(wanted[v] / static_cast<float>(quadsAround[v].size()));
            if (worstCornerAround(v) < std::min(worstBefore, worstAllowedShape))
            {
               patch.positions[v] = before;
            }
            largestMove = std::max(largestMove, glm::distance(before, patch.positions[v]));
         }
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

/// \brief the lattice vertices around a window, counter-clockwise from its lowest corner.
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

/// \brief a rectangle of lattice cells whose outline has as many edges as a given loop.
struct Window
{
   glm::ivec2 size{0};
   std::size_t start = 0;        //!< the loop's point at the window's lowest corner
   glm::vec2 xAxis{1.0f, 0.0f};  //!< the window's x direction, in the plane the loop was given in
};

/// \brief finds the window that matches a counter-clockwise loop best, over all proportions, starts and rotations.
///
/// The loop needs an even number of points, at least four. A round loop gets the most compact window.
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

/// \brief two directions that span the plane across a normal, counter-clockwise seen against it.
std::array<glm::vec3, 2> planeAcross(glm::vec3 normal)
{
   const glm::vec3 other = std::abs(normal.y) < 0.9f ? glm::vec3{0.0f, 1.0f, 0.0f} : glm::vec3{0.0f, 0.0f, 1.0f};
   const glm::vec3 u = glm::normalize(glm::cross(other, normal));
   return {u, glm::cross(normal, u)};
}

/// \brief the number of cells along a face: near the wanted number, with room on both sides of a window in its middle.
int cellsAroundWindow(int wantedCells, int windowCells)
{
   const int margin = std::max(1, static_cast<int>(std::lround(0.5 * (wantedCells - windowCells))));
   return windowCells + 2 * margin;
}

/// \brief a lattice with a hole in its middle.
///
/// The hole replaces a window of the lattice with as many edges around it as the hole has, so the lattice keeps its own
/// density however small the hole is. The hole starts at the window's lowest corner and runs counter-clockwise. A ring of
/// quads around the hole would not fit: a round hole alone is already wider than the window. The free vertices still have
/// to be spread out.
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

/// \brief closes a loop of patch vertices by rings of quads around a lattice. The new vertices are free and all start in
/// the loop's middle, so the patch still has to be spread out. The extra rings are for a region that bulges out of its loop.
void fillLoop(Patch& patch, const std::vector<uint32_t>& loop, const Window& core, int extraRings)
{
   // A circle around a square lattice of that side is 4 * side / pi edges wide: the rings fill the difference. A long lattice
   // stands for a slim region, where only the short side has a difference to fill.
   constexpr double ringsPerSide = 0.5 * (4.0 / std::numbers::pi - 1.0);
   const int rings = extraRings + std::max(1, static_cast<int>(std::lround(ringsPerSide * std::min(core.size.x, core.size.y))));

   glm::vec3 middle{0.0f};
   for (const auto v : loop)
   {
      middle += patch.positions[v] / static_cast<float>(loop.size());
   }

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

/// \brief a flat disc across the z axis inside a closed rim.
Patch flatDisc(const std::vector<glm::vec3>& rim)
{
   std::vector<glm::vec2> shape;
   for (const auto& p : rim)
   {
      shape.emplace_back(p.x, p.y);
   }
   const Surface plane = [height = rim.front().z](glm::vec3 p) { return glm::vec3{p.x, p.y, height}; };

   Patch patch;
   fillLoop(patch, addLoop(patch, rim), fitWindow(shape), 0);
   spreadOut(patch, {plane, plane});
   squareUp(patch, plane);
   return patch;
}

/// \brief a sphere laid out like a box: a lattice on each of six faces. The top face can be widened, so that it has room
/// for a large hole; the faces below then shrink without shearing.
class BoxSphere
{
public:
   /// \brief the frame holds the directions of the top face's lattice and the direction of its middle.
   BoxSphere(const Sphere& sphere, const glm::mat3& frame, float topHalfAngle, float targetEdge, glm::ivec2 windowSize)
       : _sphere(sphere), _frame(frame), _widening(std::tan(0.5f * topHalfAngle) / std::tan(0.5f * quarterFace))
   {
      const float bottomHalfAngle = 2.0f * std::atan(std::tan(0.5f * quarterFace) / _widening);
      const int wantedCells = segmentsFor(2.0f * quarterFace * sphere.radius, targetEdge);
      _cells = {
         cellsAroundWindow(wantedCells, windowSize.x),
         cellsAroundWindow(wantedCells, windowSize.y),
         segmentsFor((std::numbers::pi_v<float> - topHalfAngle - bottomHalfAngle) * sphere.radius, targetEdge)
      };
   }

   glm::ivec2 topCells() const
   {
      return {_cells.x, _cells.y};
   }

   glm::vec3 topPoint(int i, int j) const
   {
      return point({i, j, _cells.z});
   }

   /// \brief adds the four side faces and the bottom face.
   void appendBelowTop(Builder& build, int part) const
   {
      for (int x = 0; x < _cells.x; ++x)
      {
         for (int z = 0; z < _cells.z; ++z)
         {
            appendQuad(build, part, {x, 0, z}, {1, 0, 0}, {0, 0, 1});
            appendQuad(build, part, {x, _cells.y, z}, {1, 0, 0}, {0, 0, 1});
         }
         for (int y = 0; y < _cells.y; ++y)
         {
            appendQuad(build, part, {x, y, 0}, {1, 0, 0}, {0, 1, 0});
         }
      }
      for (int y = 0; y < _cells.y; ++y)
      {
         for (int z = 0; z < _cells.z; ++z)
         {
            appendQuad(build, part, {0, y, z}, {0, 1, 0}, {0, 0, 1});
            appendQuad(build, part, {_cells.x, y, z}, {0, 1, 0}, {0, 0, 1});
         }
      }
   }

   static constexpr float quarterFace = 0.25f * std::numbers::pi_v<float>;  //!< from a face's middle to its edge

private:
   glm::vec3 point(glm::ivec3 corner) const
   {
      const auto onAxis = [&](int axis)
      { return std::tan((2.0f * static_cast<float>(corner[axis]) / static_cast<float>(_cells[axis]) - 1.0f) * quarterFace); };
      const glm::vec3 p = glm::normalize(glm::vec3{onAxis(0), onAxis(1), onAxis(2)});

      // Scaling the stereographic projection from the bottom widens the top and keeps every angle.
      const float below = _widening * _widening * (1.0f - p.z);
      const float above = 1.0f + p.z;
      const float sideways = 2.0f * _widening / (above + below);
      const glm::vec3 widened{sideways * p.x, sideways * p.y, (above - below) / (above + below)};
      return _sphere.centre + _sphere.radius * (_frame * widened);
   }

   void appendQuad(Builder& build, int part, glm::ivec3 corner, glm::ivec3 a, glm::ivec3 b) const
   {
      build.quad(
         part,
         build.vertex(point(corner)),
         build.vertex(point(corner + a)),
         build.vertex(point(corner + a + b)),
         build.vertex(point(corner + b))
      );
   }

   Sphere _sphere;
   glm::mat3 _frame;
   float _widening;
   glm::ivec3 _cells{0};
};

/// \brief a loop on a sphere, seen from the middle of the sphere.
struct SphereLoop
{
   std::vector<glm::vec3> points;    //!< counter-clockwise seen from outside
   std::vector<glm::vec3> sideways;  //!< the direction from the loop's middle to each point
   std::vector<float> angles;        //!< how far each point is from the loop's middle
   float widestAngle = 0.0f;
};

/// \brief the angle from one direction to another, counter-clockwise when seen against the axis.
float turnAround(glm::vec3 axis, glm::vec3 from, glm::vec3 to)
{
   return std::atan2(glm::dot(axis, glm::cross(from, to)), glm::dot(from, to));
}

/// \brief measures a loop from a direction it runs around, and turns it counter-clockwise.
SphereLoop measureLoop(const Sphere& sphere, std::vector<glm::vec3> points, glm::vec3 middle)
{
   const auto sidewaysOf = [&](glm::vec3 p)
   {
      const glm::vec3 direction = p - sphere.centre;
      return glm::normalize(direction - glm::dot(direction, middle) * middle);
   };
   // Counting the turns around the middle also works for a few coarse points, whose area may face the wrong way.
   float turned = 0.0f;
   for (std::size_t k = 0; k < points.size(); ++k)
   {
      turned += turnAround(middle, sidewaysOf(points[k]), sidewaysOf(points[(k + 1) % points.size()]));
   }
   if (turned < 0.0f)
   {
      std::reverse(points.begin(), points.end());
   }

   SphereLoop loop;
   loop.points = std::move(points);
   for (const auto& p : loop.points)
   {
      loop.sideways.push_back(sidewaysOf(p));
      loop.angles.push_back(std::acos(std::clamp(glm::dot(p - sphere.centre, middle) / sphere.radius, -1.0f, 1.0f)));
      loop.widestAngle = std::max(loop.widestAngle, loop.angles.back());
   }
   return loop;
}

/// \brief the middle of what a hole leaves of a sphere.
glm::vec3 middleOfRest(const Sphere& sphere, const SphereLoop& hole, float holeShare)
{
   constexpr float mostlyCovered = 0.75f;
   if (holeShare > mostlyCovered)
   {
      return glm::normalize(loopCentre(hole.points) - sphere.centre);
   }
   glm::vec3 holeFacing{0.0f};
   for (std::size_t k = 0; k < hole.points.size(); ++k)
   {
      holeFacing += glm::cross(hole.points[k] - sphere.centre, hole.points[(k + 1) % hole.points.size()] - sphere.centre);
   }
   return -glm::normalize(holeFacing);
}

/// \brief the share of the sphere inside a loop, seen from the loop's middle.
float enclosedShare(const SphereLoop& loop, glm::vec3 middle)
{
   float solidAngle = 0.0f;
   for (std::size_t k = 0; k < loop.points.size(); ++k)
   {
      const std::size_t next = (k + 1) % loop.points.size();
      const float averageHeight = 0.5f * (std::cos(loop.angles[k]) + std::cos(loop.angles[next]));
      solidAngle += turnAround(middle, loop.sideways[k], loop.sideways[next]) * (1.0f - averageHeight);
   }
   return solidAngle / (4.0f * std::numbers::pi_v<float>);
}

/// \brief the window that fits a loop, in the plane across the loop's middle.
Window fitWindow(const SphereLoop& loop, const std::array<glm::vec3, 2>& plane)
{
   std::vector<glm::vec2> shape;
   for (std::size_t k = 0; k < loop.points.size(); ++k)
   {
      shape.push_back(loop.angles[k] * glm::vec2{glm::dot(loop.sideways[k], plane[0]), glm::dot(loop.sideways[k], plane[1])});
   }
   return fitWindow(shape);
}

/// \brief maps a sphere to a plane and keeps every angle. The point opposite to the middle has no place on the map.
///
/// Circles stay circles, so a region left by round holes is convex on the map when that point lies in all of the holes.
FlatMap mapAround(const Sphere& sphere, glm::vec3 middle)
{
   const auto toMap = [=](glm::vec3 p)
   {
      const glm::vec3 direction = glm::normalize(p - sphere.centre);
      const float height = glm::dot(direction, middle);
      return (direction - height * middle) / std::max(1.0f + height, std::numeric_limits<float>::epsilon());
   };
   const auto fromMap = [=](glm::vec3 p)
   {
      const float squared = glm::dot(p, p);
      return sphere.centre + sphere.radius * (2.0f * p + (1.0f - squared) * middle) / (1.0f + squared);
   };
   return {toMap, fromMap};
}

/// \brief arranges a patch on a sphere from several views and keeps the one with the best worst corner.
///
/// The view against the safe direction cannot fold, but it may look at the region from far aside and crowd its quads. The
/// view onto the region's own middle spaces them evenly, but its outline may not be convex.
void arrangeOnSphere(Patch& patch, const Sphere& sphere, glm::vec3 regionMiddle, glm::vec3 safeMiddle)
{
   const Surface ontoSphere = [&](glm::vec3 p) { return sphere.centre + sphere.radius * glm::normalize(p - sphere.centre); };

   Patch best;
   float bestShape = -std::numeric_limits<float>::max();
   for (const float safeShare : {0.0f, 0.5f, 1.0f})
   {
      const glm::vec3 middle = glm::mix(regionMiddle, safeMiddle, safeShare);
      if (glm::dot(middle, middle) <= 0.0f)
      {
         continue;
      }
      Patch arranged = patch;
      spreadOut(arranged, mapAround(sphere, glm::normalize(middle)));
      squareUp(arranged, ontoSphere);
      const float shape = worstCornerShape(arranged);
      if (shape > bestShape)
      {
         bestShape = shape;
         best = std::move(arranged);
      }
   }
   patch = std::move(best);
}

/// \brief the rings a region of a sphere needs besides those of a flat disc, because it is wider than the loop around it.
int ringsForBulge(const Sphere& sphere, const std::vector<glm::vec3>& loop, float regionShare)
{
   // Taken as round: the region reaches this far from its middle, and a disc on the far side with the loop's length this far.
   const float regionAngle = std::acos(std::clamp(1.0f - 2.0f * regionShare, -1.0f, 1.0f));
   const float discAngle = std::asin(std::min(1.0f, loopLength(loop) / (2.0f * std::numbers::pi_v<float> * sphere.radius)));
   if (regionAngle <= discAngle)
   {
      return 0;
   }
   // Square quads have the same size everywhere on a map that keeps angles and unrolls the rings into rows.
   const float height = std::log(std::tan(0.5f * regionAngle) / std::tan(0.5f * discAngle));
   return static_cast<int>(std::lround(height * static_cast<float>(loop.size()) / (2.0f * std::numbers::pi_v<float>)));
}

/// \brief covers what a hole leaves of a sphere. The loop around the hole needs an even number of points, at least four.
void appendHoledSphere(
   Builder& build,
   int part,
   const Sphere& sphere,
   const std::vector<glm::vec3>& loop,
   glm::vec3 holeMiddle,
   float targetEdge
)
{
   constexpr float widestRingStretch = 2.0f;  // rings keep the hole's count and may get this much wider at the equator

   const Surface ontoSphere = [&](glm::vec3 p) { return sphere.centre + sphere.radius * glm::normalize(p - sphere.centre); };
   const auto hole = measureLoop(sphere, loop, holeMiddle);
   const auto plane = planeAcross(holeMiddle);
   const float holeShare = enclosedShare(hole, holeMiddle);
   const float equator = 2.0f * std::numbers::pi_v<float> * sphere.radius;

   Patch patch;
   if ((holeShare < 0.5f) && (loopLength(hole.points) * widestRingStretch < equator))
   {
      const auto window = fitWindow(hole, plane);
      const float roomForOneRow = hole.widestAngle + targetEdge / sphere.radius;
      const float halfOfTheRest = 0.5f * (hole.widestAngle + std::numbers::pi_v<float>);
      const float topHalfAngle = std::max(BoxSphere::quarterFace, std::min(roomForOneRow, halfOfTheRest));
      const glm::vec3 xAxis = window.xAxis.x * plane[0] + window.xAxis.y * plane[1];
      const BoxSphere box(sphere, glm::mat3(xAxis, glm::cross(holeMiddle, xAxis), holeMiddle), topHalfAngle, targetEdge, window.size);
      box.appendBelowTop(build, part);

      auto points = hole.points;
      std::rotate(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(window.start), points.end());
      patch = latticeAroundHole(box.topCells(), window.size, points, [&](int i, int j) { return box.topPoint(i, j); });
      spreadOut(patch, mapAround(sphere, holeMiddle));
      squareUp(patch, ontoSphere);
   }
   else
   {
      const glm::vec3 restMiddle = middleOfRest(sphere, hole, holeShare);
      const auto rest = measureLoop(sphere, hole.points, restMiddle);
      const auto core = fitWindow(rest, planeAcross(restMiddle));
      fillLoop(patch, addLoop(patch, rest.points), core, ringsForBulge(sphere, rest.points, 1.0f - holeShare));
      arrangeOnSphere(patch, sphere, restMiddle, -holeMiddle);
   }
   append(build, part, patch);
}

bool contains(const Sphere& sphere, glm::vec3 p)
{
   return glm::distance(p, sphere.centre) < sphere.radius;
}

/// \brief the arc on which two spheres meet, from one junction to the other, on the side outside the third sphere.
class SeamArc
{
public:
   SeamArc(const Sphere& a, const Sphere& b, const Sphere& third, glm::vec3 from, glm::vec3 to) : _from(from), _to(to)
   {
      const glm::vec3 apart = b.centre - a.centre;
      const float distance = glm::length(apart);
      _axis = apart / distance;
      const float along = 0.5f * (distance + (a.radius * a.radius - b.radius * b.radius) / distance);
      _centre = a.centre + along * _axis;

      const glm::vec3 start = _from - _centre;
      const glm::vec3 end = _to - _centre;
      _angle = std::atan2(glm::dot(_axis, glm::cross(start, end)), glm::dot(start, end));
      if (contains(third, point(0.5f)))
      {
         _angle -= std::copysign(2.0f * std::numbers::pi_v<float>, _angle);
      }
   }

   float length() const
   {
      return std::abs(_angle) * glm::distance(_from, _centre);
   }

   /// \brief count + 1 points; the first and the last are the junctions themselves, so that all seams share them.
   std::vector<glm::vec3> points(int count) const
   {
      std::vector<glm::vec3> result{_from};
      for (int k = 1; k < count; ++k)
      {
         result.push_back(point(static_cast<float>(k) / static_cast<float>(count)));
      }
      result.push_back(_to);
      return result;
   }

private:
   glm::vec3 point(float share) const
   {
      const glm::vec3 start = _from - _centre;
      const float angle = share * _angle;
      return _centre + std::cos(angle) * start + std::sin(angle) * glm::cross(_axis, start);
   }

   glm::vec3 _from;
   glm::vec3 _to;
   glm::vec3 _axis{0.0f};
   glm::vec3 _centre{0.0f};
   float _angle = 0.0f;
};

/// \brief picks one edge count per seam so that every part gets an even number of edges around it.
///
/// Only a region with an even outline can be all quads. Each part touches two of the three seams, so the three counts have
/// to be all even or all odd: the choice that stays closer to the wanted edge length wins.
std::array<int, 3> countsForJunction(const std::vector<SeamArc>& arcs, float targetEdge)
{
   constexpr int fewestEdges = 2;

   std::array<int, 3> best{};
   float smallestError = std::numeric_limits<float>::max();
   for (const int parity : {0, 1})
   {
      std::array<int, 3> counts{};
      float error = 0.0f;
      for (std::size_t s = 0; s < counts.size(); ++s)
      {
         const float wanted = arcs[s].length() / targetEdge;
         counts[s] =
            std::max(fewestEdges + parity, 2 * static_cast<int>(std::lround(0.5f * (wanted - static_cast<float>(parity)))) + parity);
         error += std::abs(std::log(static_cast<float>(counts[s]) / wanted));
      }
      if (error < smallestError)
      {
         smallestError = error;
         best = counts;
      }
   }
   return best;
}

/// \brief the two points that lie on all three spheres, or nothing.
std::optional<std::array<glm::vec3, 2>> commonPoints(const std::array<Sphere, 3>& spheres)
{
   const auto& [a, b, c] = spheres;
   const glm::vec3 toB = b.centre - a.centre;
   const glm::vec3 toC = c.centre - a.centre;
   const glm::vec3 across = glm::cross(toB, toC);
   const float acrossSquared = glm::dot(across, across);
   if (acrossSquared <= 0.0f)
   {
      return std::nullopt;
   }

   // Both points have the same distance to the plane through the three centres; this is their common foot on it.
   const float powerB = 0.5f * (glm::dot(toB, toB) + a.radius * a.radius - b.radius * b.radius);
   const float powerC = 0.5f * (glm::dot(toC, toC) + a.radius * a.radius - c.radius * c.radius);
   const glm::vec3 foot = (powerB * glm::cross(toC, across) + powerC * glm::cross(across, toB)) / acrossSquared;
   const float heightSquared = a.radius * a.radius - glm::dot(foot, foot);
   if (heightSquared <= 0.0f)
   {
      return std::nullopt;
   }
   const glm::vec3 up = across * std::sqrt(heightSquared / acrossSquared);
   return std::array<glm::vec3, 2>{a.centre + foot + up, a.centre + foot - up};
}

/// \brief the direction in which two others cover a sphere most deeply, or nothing when they do not overlap on it.
std::optional<glm::vec3> coveredDirection(const Sphere& sphere, const Sphere& other, const Sphere& another)
{
   constexpr int steps = 256;

   struct Cap
   {
      glm::vec3 direction;
      float cosine;  //!< of the angle from the cap's middle to its edge
   };
   const auto capOf = [&](const Sphere& cover)
   {
      const glm::vec3 apart = cover.centre - sphere.centre;
      const float distance = glm::length(apart);
      const float along = 0.5f * (distance + (sphere.radius * sphere.radius - cover.radius * cover.radius) / distance);
      return Cap{apart / distance, along / sphere.radius};
   };
   const Cap first = capOf(other);
   const Cap second = capOf(another);

   std::optional<glm::vec3> best;
   float bestClearance = 0.0f;
   for (int step = 0; step <= steps; ++step)
   {
      const glm::vec3 between = glm::mix(first.direction, second.direction, static_cast<float>(step) / static_cast<float>(steps));
      if (glm::dot(between, between) <= 0.0f)
      {
         continue;
      }
      const glm::vec3 direction = glm::normalize(between);
      const float clearance =
         std::min(glm::dot(direction, first.direction) - first.cosine, glm::dot(direction, second.direction) - second.cosine);
      if (clearance > bestClearance)
      {
         bestClearance = clearance;
         best = direction;
      }
   }
   return best;
}
/// \brief one face of a plate with a round hole, and the points around its outline.
struct HoledSquare
{
   Patch patch;
   std::vector<glm::vec3> outline;
};

/// \brief rings from the hole to the outline, which gets the hole's count. The hole needs a point on each diagonal.
HoledSquare ringsInSquare(float halfSide, const std::vector<glm::vec3>& hole, float targetEdge)
{
   HoledSquare result;
   float averageLength = 0.0f;
   for (const auto& p : hole)
   {
      // Straight out from the middle, so that the lines between the rings do not lean.
      const float reach = halfSide / std::max(std::abs(p.x), std::abs(p.y));
      result.outline.emplace_back(reach * p.x, reach * p.y, p.z);
      averageLength += glm::distance(p, result.outline.back()) / static_cast<float>(hole.size());
   }

   const int rows = segmentsFor(averageLength, targetEdge);
   auto outer = addLoop(result.patch, result.outline);
   for (int row = 1; row <= rows; ++row)
   {
      std::vector<glm::vec3> points;
      for (std::size_t k = 0; k < hole.size(); ++k)
      {
         points.push_back(glm::mix(result.outline[k], hole[k], static_cast<float>(row) / static_cast<float>(rows)));
      }
      const auto inner = addLoop(result.patch, points);
      addBand(result.patch, outer, inner);
      outer = inner;
   }
   return result;
}

/// \brief a lattice of quads of the wanted size, with a window for the hole.
HoledSquare latticeInSquare(float halfSide, const std::vector<glm::vec3>& hole, float targetEdge)
{
   HoledSquare result;
   const float z = hole.front().z;
   const int windowSide = static_cast<int>(hole.size()) / 4;
   const int cells = cellsAroundWindow(segmentsFor(2.0f * halfSide, targetEdge), windowSide);
   const auto onSide = [&](int index) { return halfSide * (2.0f * static_cast<float>(index) / static_cast<float>(cells) - 1.0f); };
   const auto latticePoint = [&](int i, int j) { return glm::vec3{onSide(i), onSide(j), z}; };
   for (const auto& corner : windowLoop({0, 0}, {cells, cells}))
   {
      result.outline.push_back(latticePoint(corner.x, corner.y));
   }
   result.patch = latticeAroundHole({cells, cells}, {windowSide, windowSide}, hole, latticePoint);
   const Surface plane = [z](glm::vec3 p) { return glm::vec3{p.x, p.y, z}; };
   spreadOut(result.patch, {plane, plane});
   squareUp(result.patch, plane);
   return result;
}
}  // namespace

Layout plateWithCylinder(float halfSide, float thickness, float radius, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // The one count shared by both circles: a multiple of four, so that a point of the circle lies on each diagonal.
   const int circleCount = 4 * segmentsFor(0.5f * std::numbers::pi_v<float> * radius, targetEdge);
   const int height = segmentsFor(thickness, targetEdge);
   const float halfThickness = 0.5f * thickness;
   const auto circle = [&](float z)
   {
      constexpr float lowestCorner = -0.75f * std::numbers::pi_v<float>;
      std::vector<glm::vec3> points;
      for (int k = 0; k < circleCount; ++k)
      {
         const float angle = lowestCorner + 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(circleCount);
         points.emplace_back(radius * std::cos(angle), radius * std::sin(angle), z);
      }
      return points;
   };

   // The lattice keeps its density around a small hole. Rings are better when the hole leaves only a thin frame.
   const auto lattice = latticeInSquare(halfSide, circle(halfThickness), targetEdge);
   const auto rings = ringsInSquare(halfSide, circle(halfThickness), targetEdge);
   const auto& best = worstCornerShape(rings.patch) > worstCornerShape(lattice.patch) ? rings : lattice;
   for (const float z : {halfThickness, -halfThickness})
   {
      auto patch = best.patch;
      for (auto& p : patch.positions)
      {
         p.z = z;
      }
      append(build, 0, patch);
   }

   const auto appendWall = [&](int part, const std::vector<glm::vec3>& top)
   {
      const auto wallVertex = [&](std::size_t k, int row)
      {
         const glm::vec3 p = top[k % top.size()];
         return build.vertex({p.x, p.y, halfThickness - thickness * static_cast<float>(row) / static_cast<float>(height)});
      };
      for (std::size_t k = 0; k < top.size(); ++k)
      {
         for (int row = 0; row < height; ++row)
         {
            build.quad(part, wallVertex(k, row), wallVertex(k + 1, row), wallVertex(k + 1, row + 1), wallVertex(k, row + 1));
         }
      }
   };
   appendWall(0, best.outline);
   appendWall(1, circle(halfThickness));

   orientConsistently(layout.mesh);
   layout.seamCounts = {circleCount, circleCount};
   return layout;
}

Layout unionOfBoxes(glm::vec3 minA, glm::vec3 maxA, glm::vec3 minB, glm::vec3 maxB, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // Per axis: the box edges cut the lattice; every interval between two cuts gets the same number of cells.
   std::array<std::vector<float>, 3> lattice;
   for (int axis = 0; axis < 3; ++axis)
   {
      std::vector<float> cuts{minA[axis], maxA[axis], minB[axis], maxB[axis]};
      std::sort(cuts.begin(), cuts.end());
      cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
      lattice[axis].push_back(cuts.front());
      for (std::size_t c = 0; c + 1 < cuts.size(); ++c)
      {
         const int cells = segmentsFor(cuts[c + 1] - cuts[c], targetEdge);
         for (int s = 1; s <= cells; ++s)
         {
            lattice[axis].push_back(cuts[c] + (cuts[c + 1] - cuts[c]) * s / cells);
         }
      }
   }

   const glm::ivec3 cells{
      static_cast<int>(lattice[0].size()) - 1, static_cast<int>(lattice[1].size()) - 1, static_cast<int>(lattice[2].size()) - 1
   };
   auto inside = [&](glm::vec3 p, glm::vec3 lo, glm::vec3 hi)
   { return p.x > lo.x && p.x < hi.x && p.y > lo.y && p.y < hi.y && p.z > lo.z && p.z < hi.z; };
   auto cellInside = [&](glm::ivec3 c, int& part)
   {
      const glm::vec3 centre{
         0.5f * (lattice[0][c.x] + lattice[0][c.x + 1]),
         0.5f * (lattice[1][c.y] + lattice[1][c.y + 1]),
         0.5f * (lattice[2][c.z] + lattice[2][c.z + 1])
      };
      const bool inA = inside(centre, minA, maxA);
      const bool inB = inside(centre, minB, maxB);
      part = (inB && !inA) ? 1 : 0;
      return inA || inB;
   };
   auto valid = [&](glm::ivec3 c) { return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < cells.x && c.y < cells.y && c.z < cells.z; };

   for (int x = 0; x < cells.x; ++x)
   {
      for (int y = 0; y < cells.y; ++y)
      {
         for (int z = 0; z < cells.z; ++z)
         {
            const glm::ivec3 c{x, y, z};
            int part = 0;
            if (!cellInside(c, part))
            {
               continue;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
               for (const int side : {-1, 1})
               {
                  glm::ivec3 next = c;
                  next[axis] += side;
                  int nextPart = 0;
                  if (valid(next) && cellInside(next, nextPart))
                  {
                     continue;
                  }
                  // The quad lies on the cell's face facing the outside, and it belongs to the cell's part.
                  const int plane = side > 0 ? c[axis] + 1 : c[axis];
                  const int b = (axis + 1) % 3;
                  const int d = (axis + 2) % 3;
                  auto corner = [&](int ib, int id)
                  {
                     glm::vec3 p{};
                     p[axis] = lattice[axis][plane];
                     p[b] = lattice[b][ib];
                     p[d] = lattice[d][id];
                     return build.vertex(p);
                  };
                  build.quad(part, corner(c[b], c[d]), corner(c[b] + 1, c[d]), corner(c[b] + 1, c[d] + 1), corner(c[b], c[d] + 1));
               }
            }
         }
      }
   }

   orientConsistently(layout.mesh);

   // The crease: edges that have a part-0 face on one side and a part-1 face on the other.
   std::map<Edge, std::vector<int>> partsByEdge;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      for (int i = 0; i < 4; ++i)
      {
         partsByEdge[undirected(layout.mesh.faces[f].corners[i], layout.mesh.faces[f].corners[(i + 1) % 4])].push_back(layout.facePart[f]);
      }
   }
   int crease = 0;
   for (const auto& [edge, parts] : partsByEdge)
   {
      if (parts.size() == 2 && parts[0] != parts[1])
      {
         ++crease;
      }
   }
   layout.seamCounts = {crease};
   return layout;
}

Layout sphereWithCylinder(float sphereRadius, float cylinderRadius, float offset, float height, float targetEdge)
{
   constexpr int spherePart = 0;
   constexpr int cylinderPart = 1;
   constexpr int measuringPoints = 256;

   Layout layout;
   const float farthest = std::abs(offset) + cylinderRadius;
   const float nearest = std::max(0.0f, std::abs(offset) - cylinderRadius);
   const float seamTop = std::sqrt(std::max(0.0f, sphereRadius * sphereRadius - nearest * nearest));
   if ((farthest >= sphereRadius) || (height <= seamTop))
   {
      return layout;
   }

   const auto seamPoints = [&](int count)
   {
      std::vector<glm::vec3> points;
      for (int k = 0; k < count; ++k)
      {
         const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(count);
         const float x = offset + cylinderRadius * std::cos(angle);
         const float y = cylinderRadius * std::sin(angle);
         points.emplace_back(x, y, std::sqrt(sphereRadius * sphereRadius - x * x - y * y));
      }
      return points;
   };

   // The one count both parts use, from the seam's true length: a multiple of four, so that the cap stays symmetric.
   const auto seam = seamPoints(4 * segmentsFor(0.25f * loopLength(seamPoints(measuringPoints)), targetEdge));

   Builder build(layout);
   appendHoledSphere(build, spherePart, {{0.0f, 0.0f, 0.0f}, sphereRadius}, seam, glm::normalize(loopCentre(seam)), targetEdge);

   std::vector<glm::vec3> rim;
   float averageLength = 0.0f;
   for (const auto& p : seam)
   {
      rim.emplace_back(p.x, p.y, height);
      averageLength += (height - p.z) / static_cast<float>(seam.size());
   }
   const int rows = segmentsFor(averageLength, targetEdge);
   const auto tubeVertex = [&](std::size_t k, int row)
   {
      const std::size_t column = k % seam.size();
      return build.vertex(glm::mix(seam[column], rim[column], static_cast<float>(row) / static_cast<float>(rows)));
   };
   for (std::size_t k = 0; k < seam.size(); ++k)
   {
      for (int row = 0; row < rows; ++row)
      {
         build.quad(cylinderPart, tubeVertex(k, row), tubeVertex(k + 1, row), tubeVertex(k + 1, row + 1), tubeVertex(k, row + 1));
      }
   }
   append(build, cylinderPart, flatDisc(rim));

   orientConsistently(layout.mesh);
   layout.seamCounts = {static_cast<int>(seam.size())};
   return layout;
}

Layout unionOfThreeSpheres(const std::array<Sphere, 3>& spheres, float targetEdge)
{
   Layout layout;
   const auto junctions = commonPoints(spheres);
   if (!junctions)
   {
      return layout;
   }
   std::array<glm::vec3, 3> covered{};
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      const auto direction = coveredDirection(spheres[s], spheres[(s + 1) % 3], spheres[(s + 2) % 3]);
      if (!direction)
      {
         return layout;
      }
      covered[s] = *direction;
   }

   // Seam s joins sphere s with the next one.
   std::vector<SeamArc> arcs;
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      arcs.emplace_back(spheres[s], spheres[(s + 1) % 3], spheres[(s + 2) % 3], (*junctions)[0], (*junctions)[1]);
   }
   const auto counts = countsForJunction(arcs, targetEdge);
   std::array<std::vector<glm::vec3>, 3> seams;
   for (std::size_t s = 0; s < seams.size(); ++s)
   {
      seams[s] = arcs[s].points(counts[s]);
   }

   Builder build(layout);
   for (std::size_t s = 0; s < spheres.size(); ++s)
   {
      // Down the seam with the next sphere and back up the seam with the previous one, each junction once.
      const auto& down = seams[s];
      const auto& up = seams[(s + 2) % 3];
      std::vector<glm::vec3> loop(down.begin(), down.end() - 1);
      loop.insert(loop.end(), up.rbegin(), up.rend() - 1);
      appendHoledSphere(build, static_cast<int>(s), spheres[s], loop, covered[s], targetEdge);
   }

   orientConsistently(layout.mesh);
   layout.seamCounts.assign(counts.begin(), counts.end());
   return layout;
}
}  // namespace seamproto
