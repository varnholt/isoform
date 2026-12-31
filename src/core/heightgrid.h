#ifndef HEIGHTGRID_H
#define HEIGHTGRID_H

#include <glm/vec2.hpp>
#include <vector>

/// \brief heights measured at evenly spaced points: the ground a Scatter Field lies on, in the space of its object.
/// Between the points the ground is taken as smooth, so bumps smaller than the spacing are lost.
struct HeightGrid
{
   /// where there is no ground
   static constexpr float no_ground = -1.0e9f;
   static constexpr int max_points = 65;  //!< along one side

   int columns = 0;  //!< along x; 0: no ground was measured, the plane z = 0 stands in
   int rows = 0;     //!< along y
   glm::vec2 origin{0.0f};
   glm::vec2 spacing{1.0f};
   std::vector<float> heights;  //!< row by row, millimetres

   bool operator==(const HeightGrid&) const = default;

   bool isGround(int column, int row) const;
   float at(int column, int row) const;

   /// \brief true when the numbers fit together, as read from a file.
   bool isValid() const;

   /// \brief leaves out every second row and column as long as no height moves by more than \p tolerance_mm, so flat and
   /// gently rolling ground takes few numbers.
   void simplify(float tolerance_mm);

   /// \brief the numbers shaders/copies.glsl reads.
   std::vector<float> shaderValues() const;
};

#endif  // HEIGHTGRID_H
