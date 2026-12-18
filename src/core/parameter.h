#ifndef PARAMETER_H
#define PARAMETER_H

#include <glm/vec3.hpp>
#include <limits>
#include <string>

/// \brief the GLSL type a node parameter has in generated code.
enum class ParameterType
{
   Float,
   Vec2,
   Vec3,
   Bool,
};

/// \brief what a parameter measures; decides how it is shown and converted.
enum class ParameterUnit
{
   Length,  //!< millimetres in the scene and in GLSL, shown in the user's display unit
   Angle,   //!< degrees in the scene and the UI, radians in GLSL
   Scalar,  //!< plain number
   Count,   //!< whole number of copies or steps, stored as float
   Color,   //!< linear RGB, 0..1 per component, shown with a colour picker
};

/// \brief describes one parameter of a node type, read from the node's GLSL header.
struct ParameterSpec
{
   std::string name;   //!< GLSL identifier, also the key in saved scenes
   std::string label;  //!< text shown in the UI
   ParameterType type = ParameterType::Float;
   ParameterUnit unit = ParameterUnit::Scalar;
   glm::vec3 default_value{0.0f};  //!< unused components are 0
   float min_value = -std::numeric_limits<float>::infinity();
   float max_value = std::numeric_limits<float>::infinity();
};

/// \brief returns how many float components a parameter type has (bool counts as 1).
int componentCount(ParameterType type);

/// \brief returns the GLSL type name ("float", "vec2", "vec3", "int" for bool).
const char* glslTypeName(ParameterType type);

/// \brief clamps every used component of a value to the spec's range; bools become 0 or 1.
glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value);

#endif  // PARAMETER_H
