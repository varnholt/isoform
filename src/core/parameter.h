#ifndef PARAMETER_H
#define PARAMETER_H

#include <glm/vec3.hpp>
#include <limits>
#include <string>
#include <vector>

/// \brief the GLSL type a node parameter has in generated code.
enum class ParameterType
{
   Float,
   Vec2,
   Vec3,
   Bool,
   Points,  //!< a closed outline: a list of points (x, y, corner rounding, -1 for smooth); see NodeInstance::points
};

/// \brief the fewest and the most points a point list holds. The shader keeps room for the most, so adding or
/// removing a point never recompiles.
constexpr int min_list_points = 3;
constexpr int max_list_points = 32;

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
   std::vector<glm::vec3> default_points;  //!< points parameters only: x, y and corner rounding per point
};

/// \brief returns how many float components a parameter type has (bool counts as 1, a point list 3 per point).
int componentCount(ParameterType type);

/// \brief returns the GLSL type name ("float", "vec2", "vec3", "int" for bool and for a point list, which arrives as
/// the index of its first number).
const char* glslTypeName(ParameterType type);

/// \brief clamps every used component of a value to the spec's range; bools become 0 or 1.
glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value);

/// \brief keeps a point list within min_list_points..max_list_points (a short list gets the spec's defaults) and
/// its corner roundings at zero or more, or -1 for a smooth point (any negative rounding becomes -1).
std::vector<glm::vec3> clampPoints(const ParameterSpec& spec, std::vector<glm::vec3> points);

#endif  // PARAMETER_H
