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
#include <map>
#include <numbers>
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

/// \brief moves every free vertex to the middle of its neighbours, along the surface, until nothing moves any more.
///
/// It untangles a patch from any start, but crowds the quads around a small hole: squareUp() evens them out.
void spreadOut(Patch& patch, const Surface& ontoSurface)
{
   constexpr int maxSweeps = 2000;
   std::vector<std::vector<uint32_t>> neighbours(patch.positions.size());
   for (const auto& quad : patch.quads)
   {
      for (int i = 0; i < 4; ++i)
      {
         neighbours[quad[i]].push_back(quad[(i + 1) % 4]);
         neighbours[quad[i]].push_back(quad[(i + 3) % 4]);
      }
   }

   const float settled = settledMove(patch);
   float largestMove = settled;
   for (int sweep = 0; (sweep < maxSweeps) && (largestMove >= settled); ++sweep)
   {
      largestMove = 0.0f;
      for (std::size_t v = 0; v < patch.positions.size(); ++v)
      {
         if (patch.pinned[v])
         {
            continue;
         }
         glm::vec3 sum{0.0f};
         for (const auto neighbour : neighbours[v])
         {
            sum += patch.positions[neighbour];
         }
         const glm::vec3 moved = ontoSurface(sum / static_cast<float>(neighbours[v].size()));
         largestMove = std::max(largestMove, glm::distance(moved, patch.positions[v]));
         patch.positions[v] = moved;
      }
   }
}

/// \brief pulls every quad toward the square that fits it best, with a size between its own and the patch's average.
///
/// A free vertex moves to the average of the places its quads want it at. The patch must not have folds.
void squareUp(Patch& patch, const Surface& ontoSurface)
{
   constexpr int maxSweeps = 2000;
   constexpr float ownSizeShare = 0.5f;

   std::vector<int> quadCount(patch.positions.size(), 0);
   for (const auto& quad : patch.quads)
   {
      for (const auto v : quad)
      {
         ++quadCount[v];
      }
   }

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
            const glm::vec3 moved = ontoSurface(wanted[v] / static_cast<float>(quadCount[v]));
            largestMove = std::max(largestMove, glm::distance(moved, patch.positions[v]));
            patch.positions[v] = moved;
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

/// \brief the lattice vertices around a square window, counter-clockwise from its lowest corner.
std::vector<glm::ivec2> windowLoop(int first, int side)
{
   std::vector<glm::ivec2> loop;
   const int last = first + side;
   for (int s = 0; s < side; ++s)
   {
      loop.emplace_back(first + s, first);
   }
   for (int s = 0; s < side; ++s)
   {
      loop.emplace_back(last, first + s);
   }
   for (int s = 0; s < side; ++s)
   {
      loop.emplace_back(last - s, last);
   }
   for (int s = 0; s < side; ++s)
   {
      loop.emplace_back(first, last - s);
   }
   return loop;
}

/// \brief the number of cells along a square face: near the wanted number, with room for the hole in its middle.
int sideAroundHole(int wantedSide, int holeSide)
{
   const int margin = std::max(1, static_cast<int>(std::lround(0.5 * (wantedSide - holeSide))));
   return holeSide + 2 * margin;
}

/// \brief a square lattice with a round hole in its middle.
///
/// The hole replaces a window of the lattice with as many edges around it as the hole has, so the lattice keeps its own
/// density however small the hole is. The hole starts at the window's lowest corner and runs counter-clockwise. A ring of
/// quads around the hole would not fit: the hole alone is already wider than the window.
Patch squareAroundHole(int side, const std::vector<glm::vec3>& hole, const LatticePoint& latticePoint, const Surface& ontoSurface)
{
   Patch patch;
   const int holeSide = static_cast<int>(hole.size()) / 4;
   const int first = (side - holeSide) / 2;
   const int last = first + holeSide;

   std::map<std::pair<int, int>, uint32_t> vertices;
   const auto window = windowLoop(first, holeSide);
   for (std::size_t k = 0; k < hole.size(); ++k)
   {
      vertices[{window[k].x, window[k].y}] = patch.add(hole[k], true);
   }
   for (int i = 0; i <= side; ++i)
   {
      for (int j = 0; j <= side; ++j)
      {
         const bool inWindow = (i >= first) && (i <= last) && (j >= first) && (j <= last);
         if (!inWindow)
         {
            const bool onOutline = (i == 0) || (j == 0) || (i == side) || (j == side);
            vertices[{i, j}] = patch.add(latticePoint(i, j), onOutline);
         }
      }
   }
   for (int i = 0; i < side; ++i)
   {
      for (int j = 0; j < side; ++j)
      {
         const bool inWindow = (i >= first) && (i < last) && (j >= first) && (j < last);
         if (!inWindow)
         {
            patch.quads.push_back({vertices[{i, j}], vertices[{i + 1, j}], vertices[{i + 1, j + 1}], vertices[{i, j + 1}]});
         }
      }
   }

   spreadOut(patch, ontoSurface);
   squareUp(patch, ontoSurface);
   return patch;
}

/// \brief fills a closed rim, with a multiple of four edges, by rings of quads around a square lattice.
Patch discInsideRim(const std::vector<glm::vec3>& rim, const Surface& ontoSurface)
{
   // A circle with 4 * side edges is 4 * side / pi edges wide: the rings fill what the lattice leaves on both sides.
   constexpr double ringsPerSide = 0.5 * (4.0 / std::numbers::pi - 1.0);

   Patch patch;
   const int side = static_cast<int>(rim.size()) / 4;
   const int rings = std::max(1, static_cast<int>(std::lround(ringsPerSide * side)));

   const glm::vec3 centre = loopCentre(rim);

   std::vector<uint32_t> outer;
   for (const auto& p : rim)
   {
      outer.push_back(patch.add(p, true));
   }
   const auto addRing = [&](const std::vector<uint32_t>& inner)
   {
      for (std::size_t k = 0; k < rim.size(); ++k)
      {
         const std::size_t next = (k + 1) % rim.size();
         patch.quads.push_back({outer[k], outer[next], inner[next], inner[k]});
      }
      outer = inner;
   };
   for (int ring = 1; ring < rings; ++ring)
   {
      std::vector<uint32_t> inner;
      for (std::size_t k = 0; k < rim.size(); ++k)
      {
         inner.push_back(patch.add(centre, false));
      }
      addRing(inner);
   }

   std::map<std::pair<int, int>, uint32_t> lattice;
   for (int i = 0; i <= side; ++i)
   {
      for (int j = 0; j <= side; ++j)
      {
         lattice[{i, j}] = patch.add(centre, false);
      }
   }
   for (int i = 0; i < side; ++i)
   {
      for (int j = 0; j < side; ++j)
      {
         patch.quads.push_back({lattice[{i, j}], lattice[{i + 1, j}], lattice[{i + 1, j + 1}], lattice[{i, j + 1}]});
      }
   }
   std::vector<uint32_t> latticeEdge;
   for (const auto& corner : windowLoop(0, side))
   {
      latticeEdge.push_back(lattice[{corner.x, corner.y}]);
   }
   addRing(latticeEdge);

   spreadOut(patch, ontoSurface);
   squareUp(patch, ontoSurface);
   return patch;
}

/// \brief a sphere laid out like a box: a lattice on each of six faces. The top face can be widened, so that it has room
/// for a large hole; the faces below then shrink without shearing.
class BoxSphere
{
public:
   BoxSphere(float radius, glm::vec3 top, float topHalfAngle, float targetEdge, int holeSide)
       : _radius(radius), _widening(std::tan(0.5f * topHalfAngle) / std::tan(0.5f * quarterFace))
   {
      const glm::vec3 across = std::abs(top.y) < 0.9f ? glm::vec3{0.0f, 1.0f, 0.0f} : glm::vec3{0.0f, 0.0f, 1.0f};
      const glm::vec3 u = glm::normalize(glm::cross(across, top));
      _frame = glm::mat3(u, glm::cross(top, u), top);

      const float bottomHalfAngle = 2.0f * std::atan(std::tan(0.5f * quarterFace) / _widening);
      const float equatorFace = 2.0f * quarterFace * radius;
      _side = sideAroundHole(segmentsFor(equatorFace, targetEdge), holeSide);
      _height = segmentsFor((std::numbers::pi_v<float> - topHalfAngle - bottomHalfAngle) * radius, targetEdge);
   }

   int side() const
   {
      return _side;
   }

   glm::vec3 topPoint(int i, int j) const
   {
      return point({i, j, _height});
   }

   glm::vec3 ontoSurface(glm::vec3 p) const
   {
      return _radius * glm::normalize(p);
   }

   /// \brief adds the four side faces and the bottom face.
   void appendBelowTop(Builder& build, int part) const
   {
      for (int s = 0; s < _side; ++s)
      {
         for (int z = 0; z < _height; ++z)
         {
            for (const int wall : {0, _side})
            {
               appendQuad(build, part, {wall, s, z}, {0, 1, 0}, {0, 0, 1});
               appendQuad(build, part, {s, wall, z}, {1, 0, 0}, {0, 0, 1});
            }
         }
         for (int t = 0; t < _side; ++t)
         {
            appendQuad(build, part, {s, t, 0}, {1, 0, 0}, {0, 1, 0});
         }
      }
   }

   static constexpr float quarterFace = 0.25f * std::numbers::pi_v<float>;  //!< from a face's middle to its edge

private:
   glm::vec3 point(glm::ivec3 cell) const
   {
      const auto onAxis = [](int index, int count)
      { return std::tan((2.0f * static_cast<float>(index) / static_cast<float>(count) - 1.0f) * quarterFace); };
      const glm::vec3 p = glm::normalize(glm::vec3{onAxis(cell.x, _side), onAxis(cell.y, _side), onAxis(cell.z, _height)});

      // Scaling the stereographic projection from the bottom widens the top and keeps every angle.
      const float below = _widening * _widening * (1.0f - p.z);
      const float above = 1.0f + p.z;
      const float sideways = 2.0f * _widening / (above + below);
      return _radius * (_frame * glm::vec3{sideways * p.x, sideways * p.y, (above - below) / (above + below)});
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

   float _radius;
   float _widening;
   glm::mat3 _frame{1.0f};
   int _side = 0;
   int _height = 0;
};

/// \brief covers a sphere around a wide hole: rings run from the hole to its mirror image, and a disc closes the far side.
void appendRingedSphere(Builder& build, int part, const std::vector<glm::vec3>& hole, glm::vec3 top, float holeHalfAngle, float targetEdge)
{
   const float radius = glm::length(hole.front());
   const float farHalfAngle = std::numbers::pi_v<float> - holeHalfAngle;

   std::vector<float> startAngles;
   std::vector<glm::vec3> sideways;
   float averageLength = 0.0f;
   for (const auto& p : hole)
   {
      const float upward = glm::dot(p, top);
      sideways.push_back(glm::normalize(p - upward * top));
      startAngles.push_back(std::acos(std::clamp(upward / radius, -1.0f, 1.0f)));
      averageLength += radius * (farHalfAngle - startAngles.back()) / static_cast<float>(hole.size());
   }

   const int rows = segmentsFor(averageLength, targetEdge);
   const auto ringLoop = [&](int row)
   {
      std::vector<glm::vec3> loop;
      for (std::size_t k = 0; k < hole.size(); ++k)
      {
         const float angle = glm::mix(startAngles[k], farHalfAngle, static_cast<float>(row) / static_cast<float>(rows));
         loop.push_back(radius * (std::cos(angle) * top + std::sin(angle) * sideways[k]));
      }
      return loop;
   };

   auto upper = hole;
   for (int row = 1; row <= rows; ++row)
   {
      const auto lower = ringLoop(row);
      for (std::size_t k = 0; k < hole.size(); ++k)
      {
         const std::size_t next = (k + 1) % hole.size();
         build.quad(part, build.vertex(upper[k]), build.vertex(upper[next]), build.vertex(lower[next]), build.vertex(lower[k]));
      }
      upper = lower;
   }
   append(build, part, discInsideRim(upper, [&](glm::vec3 p) { return radius * glm::normalize(p); }));
}
}  // namespace

Layout plateWithCylinder(float halfSide, float thickness, float radius, float targetEdge)
{
   Layout layout;
   Builder build(layout);

   // The one count shared by both circles: a multiple of four, so the square outline gets the same number of
   // points on each side.
   const int circleCount = std::max(4, static_cast<int>(std::lround(2.0 * std::numbers::pi * radius / targetEdge)));
   const int perSide = std::max(1, static_cast<int>(std::lround(circleCount / 4.0)));
   const int n = 4 * perSide;
   const int height = segmentsFor(thickness, targetEdge);
   const double averageRadialLength = 0.5 * (1.0 + std::numbers::sqrt2) * halfSide - radius;
   const int rings = std::max(1, static_cast<int>(std::lround(averageRadialLength / targetEdge)));
   const float halfThickness = 0.5f * thickness;

   std::vector<glm::vec3> circle(n);
   std::vector<glm::vec3> outline(n);  // the square outline, reached along the same ray as the circle point
   for (int j = 0; j < n; ++j)
   {
      const double angle = 2.0 * std::numbers::pi * j / n;
      const double dx = std::cos(angle);
      const double dy = std::sin(angle);
      const double reach = halfSide / std::max(std::abs(dx), std::abs(dy));
      circle[j] = {static_cast<float>(radius * dx), static_cast<float>(radius * dy), 0.0f};
      outline[j] = {static_cast<float>(reach * dx), static_cast<float>(reach * dy), 0.0f};
   }

   // The plate: a ring of quads from the hole to the outline, on the top and on the bottom, and the outline's wall.
   for (const float z : {halfThickness, -halfThickness})
   {
      auto ring = [&](int k, int j)
      {
         const float t = static_cast<float>(k) / static_cast<float>(rings);
         const glm::vec3 c = circle[j % n];
         const glm::vec3 o = outline[j % n];
         return build.vertex({(1.0f - t) * c.x + t * o.x, (1.0f - t) * c.y + t * o.y, z});
      };
      for (int k = 0; k < rings; ++k)
      {
         for (int j = 0; j < n; ++j)
         {
            build.quad(0, ring(k, j), ring(k, j + 1), ring(k + 1, j + 1), ring(k + 1, j));
         }
      }
   }

   auto wallVertex = [&](const std::vector<glm::vec3>& points, int j, int i)
   {
      const glm::vec3 p = points[j % n];
      return build.vertex({p.x, p.y, halfThickness - thickness * i / height});
   };
   for (int j = 0; j < n; ++j)
   {
      for (int i = 0; i < height; ++i)
      {
         build.quad(
            0, wallVertex(outline, j, i), wallVertex(outline, j + 1, i), wallVertex(outline, j + 1, i + 1), wallVertex(outline, j, i + 1)
         );
         build.quad(
            1, wallVertex(circle, j, i), wallVertex(circle, j + 1, i), wallVertex(circle, j + 1, i + 1), wallVertex(circle, j, i + 1)
         );
      }
   }

   orientConsistently(layout.mesh);
   layout.seamCounts = {n, n};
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
   constexpr float widestRingStretch = 2.0f;  // rings that keep the seam's count may get this much wider at the equator
   constexpr float firstCorner = -0.75f * std::numbers::pi_v<float>;  // the seam starts at a corner of the face around it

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
         const float angle = firstCorner + 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(count);
         const float x = offset + cylinderRadius * std::cos(angle);
         const float y = cylinderRadius * std::sin(angle);
         points.emplace_back(x, y, std::sqrt(sphereRadius * sphereRadius - x * x - y * y));
      }
      return points;
   };

   // The one count both parts use: a multiple of four, from the seam's true length.
   const int holeSide = segmentsFor(0.25f * loopLength(seamPoints(measuringPoints)), targetEdge);
   const auto seam = seamPoints(4 * holeSide);

   const glm::vec3 top = glm::normalize(loopCentre(seam));
   float holeHalfAngle = 0.0f;
   for (const auto& p : seam)
   {
      holeHalfAngle = std::max(holeHalfAngle, std::acos(std::clamp(glm::dot(top, p) / sphereRadius, -1.0f, 1.0f)));
   }

   Builder build(layout);
   if (std::sin(holeHalfAngle) * widestRingStretch > 1.0f)
   {
      appendRingedSphere(build, spherePart, seam, top, holeHalfAngle, targetEdge);
   }
   else
   {
      const float roomForOneRow = holeHalfAngle + targetEdge / sphereRadius;
      const float halfOfTheRest = 0.5f * (holeHalfAngle + std::numbers::pi_v<float>);
      const float topHalfAngle = std::max(BoxSphere::quarterFace, std::min(roomForOneRow, halfOfTheRest));
      const BoxSphere sphere(sphereRadius, top, topHalfAngle, targetEdge, holeSide);
      sphere.appendBelowTop(build, spherePart);
      append(
         build,
         spherePart,
         squareAroundHole(
            sphere.side(), seam, [&](int i, int j) { return sphere.topPoint(i, j); }, [&](glm::vec3 p) { return sphere.ontoSurface(p); }
         )
      );
   }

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
   append(build, cylinderPart, discInsideRim(rim, [&](glm::vec3 p) { return glm::vec3{p.x, p.y, height}; }));

   orientConsistently(layout.mesh);
   layout.seamCounts = {static_cast<int>(seam.size())};
   return layout;
}
}  // namespace seamproto
