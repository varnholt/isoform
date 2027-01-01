#ifndef PARAMETER_H
#define PARAMETER_H

#include <glm/vec3.hpp>

#include <limits>
#include <string>
#include <vector>
#include "core/skeleton.h"

/// \brief the GLSL type a node parameter has in generated code.
enum class ParameterType
{
   Float,
   Vec2,
   Vec3,
   Bool,
   Points,  //!< a closed outline: a list of points (x, y, corner rounding, -1 for smooth); see NodeInstance::points
   Balls,   //!< a skeleton: a tree of balls (x, y, z, radius, parent index); see NodeInstance::balls
   Text,    //!< a line of text, drawn as the outlines of its letters; see NodeInstance::text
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
   float step = 0.0f;                        //!< one click of the field's arrows; 0 picks a step from the unit (see stepSize)
   std::vector<glm::vec3> default_points;    //!< points parameters only: x, y and corner rounding per point
   std::vector<SkeletonBall> default_balls;  //!< balls parameters only
   std::vector<std::string> choices;         //!< count parameters only: a name for each value 0, 1, ..., shown as a list
   std::string default_text;                 //!< text parameters only
   std::string zero_name;                    //!< plain numbers only: the word a field shows instead of 0, such as "standard"
};

/// \brief returns true for the parameter types that hold a list (points, balls, text) outside NodeInstance::values.
inline bool isListType(ParameterType type)
{
   return (type == ParameterType::Points) || (type == ParameterType::Balls) || (type == ParameterType::Text);
}

/// \brief returns how many float components a parameter type has (bool counts as 1, a point list 3 per point, a
/// ball list 5 per ball).
int componentCount(ParameterType type);

/// \brief returns the GLSL type name ("float", "vec2", "vec3", "int" for bool and for a point list, which arrives as
/// the index of its first number).
const char* glslTypeName(ParameterType type);

/// \brief clamps every used component of a value to the spec's range; bools become 0 or 1.
glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value);

/// \brief keeps a point list within min_list_points..max_list_points (a short list gets the spec's defaults) and
/// its corner roundings at zero or more, or -1 for a smooth point (any negative rounding becomes -1).
std::vector<glm::vec3> clampPoints(const ParameterSpec& spec, std::vector<glm::vec3> points);

/// \brief the snap steps of the editor; 0 means that kind of snapping is off.
struct StepSnap
{
   float length_mm = 0.0f;
   float angle_degrees = 0.0f;
};

/// \brief returns how far one click of a number field's arrows moves a value: the explicit step when there is one,
/// else the grid snap for lengths (1 mm without snapping), the angle snap for angles (1 degree without snapping),
/// 1 for counts, 0.05 for values limited to a range of 1 or less and 0.1 for other plain numbers.
float stepSize(ParameterUnit unit, float min_value, float max_value, float explicit_step, const StepSnap& snap);

/// \brief returns the step of a parameter's field, see stepSize.
float stepSize(const ParameterSpec& spec, const StepSnap& snap);

#endif  // PARAMETER_H
