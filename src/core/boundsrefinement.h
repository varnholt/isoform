#ifndef BOUNDSREFINEMENT_H
#define BOUNDSREFINEMENT_H

#include <glm/vec3.hpp>
#include <optional>
#include <vector>

#include "core/bounds.h"

/// \brief finds a box around everything inside a distance field, level by level, from distances sampled elsewhere
/// (on the GPU). Each level asks for the distances at the children of some cells; fed those, it narrows the cells
/// down until the box is precise enough.
///
/// Cells are refined while they may hold surface: a centre reading more than half the cell diagonal cannot have
/// surface in its cell, since the distance is never overstated. That never loses thin parts, and unlike a threshold
/// on one coarse grid it does not keep the halo where a modifier like Twist shrinks far distances: the halo gets
/// thinner with every finer level. Centres reading below zero are inside, so the box holds them for sure; cells
/// within that box need no more work.
class BoundsRefinement
{
public:
   /// \brief a cube of space: centre and side length
   struct Cell
   {
      glm::vec3 centre{0.0f};
      float size = 0.0f;
   };

   /// \brief starts with the cube around the search box.
   explicit BoundsRefinement(const Bounds& search_box);

   /// \brief returns the cells whose children are sampled next; empty once done.
   const std::vector<Cell>& cells() const;

   /// \brief returns the children per cell along each axis for the next samples.
   int split() const;

   /// \brief returns how many distances the next feed() expects: cells() times split() cubed.
   std::size_t sampleCount() const;

   /// \brief takes the distances at the children of cells(), child k = (x, y, z) of a cell at index
   /// x + split * (y + split * z), the cells one after another.
   void feed(const std::vector<float>& distances);

   /// \brief returns true once the box is found or known to be empty.
   bool isDone() const;

   /// \brief returns the box once done; nothing for an empty field.
   const std::optional<Bounds>& result() const;

   /// \brief returns the box around every sample that read as inside; nothing when none did.
   const std::optional<Bounds>& surelyInside() const;

private:
   std::vector<Cell> _cells;
   int _split = 0;
   std::optional<Bounds> _inner;  //!< the box around the sample points known to be inside
   std::optional<Bounds> _result;
   bool _done = false;
};

/// \brief returns the cube BoundsRefinement searches for a search box: around its centre, as wide as its longest side.
Bounds searchCube(const Bounds& search_box);

/// \brief returns true when a box found within the search cube comes so close to the cube's edge that the edge may
/// have cut it off: the shape then reaches further, and a larger cube is needed to find all of it.
bool mayBeCutOff(const Bounds& box, const Bounds& search_cube);

/// \brief returns true when the box holds all of the other box.
bool holds(const Bounds& box, const Bounds& other);

#endif  // BOUNDSREFINEMENT_H
