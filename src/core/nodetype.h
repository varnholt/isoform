#ifndef NODETYPE_H
#define NODETYPE_H

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/parameter.h"

/// \brief the three kinds of nodes in the library; the kind comes from the library folder.
enum class NodeKind
{
   Primitive,  //!< library/primitives: defines float sdf(vec3 p)
   Modifier,   //!< library/modifiers: defines vec3 warp(vec3 p) and/or float adjust(float d, vec3 p)
   Operation,  //!< library/operations: defines float combine(float a, float b), optionally float weight(float a, float b)
};

/// \brief which boolean an operation performs; one mode has several blend styles.
enum class BooleanMode
{
   Union,
   Subtract,
   Intersect,
};

/// \brief one node from the library: its metadata and GLSL code.
///
/// A node file starts with a header of `// @key value` lines, then plain GLSL:
///   // @node box                  unique id (required)
///   // @name Box                  UI name (defaults to the id)
///   // @category Basic            grouping in the create panel
///   // @mode union                operations only: union | subtract | intersect
///   // @blend smooth              operations only: blend style id, e.g. sharp | smooth | chamfer
///   // @param size vec3 length 20 20 20 min=0 max=100 label="Size"
/// Param types: float vec2 vec3 bool. Units: length angle scalar count.
/// Parameters are available inside the entry functions under their own names; the generator passes
/// them as extra function arguments. Other helper functions in the file must have unique names.
struct NodeType
{
   std::string id;
   std::string name;
   std::string category;
   NodeKind kind = NodeKind::Primitive;
   BooleanMode mode = BooleanMode::Union;  //!< operations only
   std::string blend;                      //!< operations only
   std::vector<ParameterSpec> parameters;
   std::string code;    //!< GLSL after the header, unchanged
   std::string origin;  //!< where it came from (embedded path or file path), for error messages

   bool has_sdf = false;      //!< primitive entry point found
   bool has_warp = false;     //!< modifier changes the point before evaluation
   bool has_adjust = false;   //!< modifier changes the distance after evaluation
   bool has_combine = false;  //!< operation entry point found
   bool has_weight = false;   //!< operation tells how much of b's material shows

   /// \brief returns the index of the named parameter or -1.
   int parameterIndex(std::string_view parameter_name) const;
};

/// \brief parses a node file; returns nothing and fills error when the header or entry points are wrong.
std::optional<NodeType> parseNodeType(std::string_view text, NodeKind kind, std::string_view origin, std::string& error);

#endif  // NODETYPE_H
