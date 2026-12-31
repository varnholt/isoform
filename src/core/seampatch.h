#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "core/seamproto.h"

/// \brief the pieces a seam layout is put together from: patches of quads, and how they are filled, spread out and evened out.
namespace seamproto
{
/// \brief collects the vertices and faces of a layout, welding vertices that share a position.
class Builder
{
public:
   explicit Builder(Layout& layout, float weldDistance = 1.0e-4f) : _layout(layout), _weldDistance(weldDistance)
   {
   }

   uint32_t vertex(glm::vec3 p)
   {
      const auto key =
         std::make_tuple(std::llround(p.x / _weldDistance), std::llround(p.y / _weldDistance), std::llround(p.z / _weldDistance));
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
   float _weldDistance;
   std::map<std::tuple<long long, long long, long long>, uint32_t> _index;
};

using Edge = std::pair<uint32_t, uint32_t>;

Edge undirected(uint32_t a, uint32_t b);

void reverseFace(PolygonFace& face);

/// \brief turns every face the same way round, so that each edge is walked once in each direction, and makes the
/// surface point outward by its enclosed volume.
void orientConsistently(PolygonMesh& mesh);

int segmentsFor(float length, float target);

using Surface = std::function<glm::vec3(glm::vec3)>;  //!< moves a point onto the surface a part lies on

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

/// \brief places every free vertex in the middle of its neighbours on a flat map.
///
/// This untangles a patch from any start: inside an outline that is convex on the map, no quad can fold there. That only
/// holds for the exact solution, so the equations are solved by conjugate gradients instead of by repeated averaging. The
/// result crowds the quads around a small hole, which squareUp() evens out.
void spreadOut(Patch& patch, const FlatMap& map);

/// \brief how far the worst corner of a quad is from square: 1 for a square, 0 for a flat or endlessly thin corner, negative
/// for a fold.
float worstCornerShape(const Patch& patch, const std::array<uint32_t, 4>& quad);

float worstCornerShape(const Patch& patch);

/// \brief pulls every quad toward the square that fits it best, with a size between its own and the patch's average.
///
/// A free vertex moves to the average of the places its quads want it at, unless that would make a
/// corner too flat or too thin: then it stays, so no fold can appear.
void squareUp(Patch& patch, const Surface& ontoSurface);

/// \brief moves the free vertices around flat, thin or folded corners to where their worst corner gets better.
///
/// Every move improves the worst corner around the vertex, so the patch as a whole never gets worse. Use it after squareUp(),
/// which cannot take back a fold.
void mendWorstCorners(Patch& patch, const Surface& ontoSurface);

void append(Builder& build, int part, const Patch& patch);

float loopLength(const std::vector<glm::vec3>& loop);

glm::vec3 loopCentre(const std::vector<glm::vec3>& loop);

/// \brief the lattice vertices around a window, counter-clockwise from its lowest corner.
std::vector<glm::ivec2> windowLoop(glm::ivec2 low, glm::ivec2 size);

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
Window fitWindow(const std::vector<glm::vec2>& loop);

/// \brief two directions that span the plane across a normal, counter-clockwise seen against it.
std::array<glm::vec3, 2> planeAcross(glm::vec3 normal);

/// \brief the number of cells along a face: near the wanted number, with room on both sides of a window in its middle.
int cellsAroundWindow(int wantedCells, int windowCells);

/// \brief a lattice with a hole in its middle.
///
/// The hole replaces a window of the lattice with as many edges around it as the hole has, so the lattice keeps its own
/// density however small the hole is. The hole starts at the window's lowest corner and runs counter-clockwise. A ring of
/// quads around the hole would not fit: a round hole alone is already wider than the window. The free vertices still have
/// to be spread out.
Patch latticeAroundHole(glm::ivec2 cells, glm::ivec2 windowSize, const std::vector<glm::vec3>& hole, const LatticePoint& latticePoint);

std::vector<uint32_t> addLoop(Patch& patch, const std::vector<glm::vec3>& points);

void addBand(Patch& patch, const std::vector<uint32_t>& outer, const std::vector<uint32_t>& inner);

/// \brief closes a loop of patch vertices by rings of quads around a lattice. The new vertices are free and all start in
/// the loop's middle, so the patch still has to be spread out. The extra rings are for a region that bulges out of its loop.
void fillLoop(Patch& patch, const std::vector<uint32_t>& loop, const Window& core, int extraRings);

/// \brief the outline of a window as a path on the lattice, with one step for every point of the loop it was fitted to.
std::vector<glm::ivec2> pathAroundWindow(const Window& window);

/// \brief walks on the lattice, one step from every point, after the given quarter turns to the left at that point.
///
/// The result is empty when the path does not return to its start, or when it touches itself.
std::vector<glm::ivec2> pathWithTurns(const std::vector<int>& turnAtPoint);

/// \brief a loop of patch vertices, and the path on the lattice that it stands for.
struct LatticeLoop
{
   std::vector<uint32_t> vertices;
   std::vector<glm::ivec2> path;
};

/// \brief closes a loop of patch vertices by the lattice cells inside its path. The new vertices are free, like those of
/// fillLoop(). The loops after the first one are holes, whose cells are left out.
void fillLoopWithLattice(Patch& patch, const std::vector<LatticeLoop>& loops);

/// \brief finds the place of each hole on the lattice inside an outline.
///
/// A hole is given as a counter-clockwise loop on the lattice's plane, with an even number of points, at least four. It gets
/// its own path where it has one, otherwise the rectangle that fits it best, without turning the lattice. The holes keep at
/// least one cell between each other and the outline. The result is empty when there is no room for that.
struct HoleShape
{
   std::vector<glm::vec2> loop;
   std::vector<glm::ivec2> ownPath;  //!< empty when the hole has no right angles
};
std::vector<std::vector<glm::ivec2>> placeHoles(const std::vector<glm::ivec2>& outline, const std::vector<HoleShape>& holes);

/// \brief the rings a region of a sphere needs besides those of a flat disc, because it is wider than the loop around it.
int ringsForBulge(float radius, const std::vector<glm::vec3>& loop, float regionShare);
}  // namespace seamproto
