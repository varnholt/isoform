#ifndef CREATIONSTEPS_H
#define CREATIONSTEPS_H

#include <string>
#include <string_view>
#include <vector>

#include "core/parameter.h"

/// \brief what one step of drag creation measures, as in 3ds Max's create mode.
enum class CreationStepKind
{
   Base,      //!< press and drag corner to corner on the floor: width along X, depth along Y
   Radius,    //!< distance from the pivot to the cursor on the floor
   Diameter,  //!< twice that distance
   Ring,      //!< distance from the cursor to the circle of the last Radius step (a torus ring)
   Height,    //!< how far above the floor the cursor points
   Length,    //!< how far the cursor moved up or down since the step started (fillets, caps, wall widths)
};

/// \brief one component of a node parameter that a creation step writes.
struct ParameterTarget
{
   int parameter = -1;  //!< index into the node's parameters
   int component = 0;   //!< 0 for float parameters, 0..2 for the x, y, z of a vector
};

/// \brief one step of drag creation and the parameters it fills.
///
/// The first step is a press and drag; every later step follows the mouse and ends with a click.
struct CreationStep
{
   CreationStepKind kind = CreationStepKind::Radius;
   std::vector<ParameterTarget> targets;         //!< all get the step's value (Base: the width along X)
   std::vector<ParameterTarget> second_targets;  //!< Base only: the depth along Y
};

/// \brief parses the steps of a `// @create` header line, e.g. "base(width, length) height(height)".
///
/// A step lists one parameter per measured value, several joined by '/' get the same value, a vector
/// component is named as "size.x". Every parameter must be a length.
/// \return false and fills error when the line is malformed or names unknown parameters
bool parseCreationSteps(
   std::string_view text,
   const std::vector<ParameterSpec>& parameters,
   std::vector<CreationStep>& steps,
   std::string& error
);

/// \brief returns the user-facing name of a step kind, e.g. "Height".
const char* creationStepName(CreationStepKind kind);

#endif  // CREATIONSTEPS_H
