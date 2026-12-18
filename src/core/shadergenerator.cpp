#include "core/shadergenerator.h"

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <tuple>
#include <utility>

namespace
{
constexpr auto empty_distance = "1e9";  // what an empty group or scene reports: far away from everything
constexpr auto empty_surface = "Surface(1e9, vec3(0.0), 1.0, 0.0, -1.0)";
constexpr auto matrix_size = 16;
constexpr auto large_literal = 1e30f;  // stands in for infinite values, which GLSL cannot spell
constexpr auto short_precision = 6;    // digits tried first, so typical values stay readable
constexpr auto full_precision = 9;     // digits that always give back the same float

/// \brief the prefix of a node kind's renamed entry functions and the entry functions it may define.
struct EntryNames
{
   const char* prefix;
   std::vector<const char*> entries;
};

EntryNames entryNamesFor(NodeKind kind)
{
   switch (kind)
   {
      case NodeKind::Primitive:
         return {"prim", {"sdf"}};
      case NodeKind::Modifier:
         return {"mod", {"warp", "adjust"}};
      case NodeKind::Operation:
         return {"op", {"combine", "weight"}};
   }
   return {"node", {}};
}

const char* kindName(NodeKind kind)
{
   switch (kind)
   {
      case NodeKind::Primitive:
         return "primitive";
      case NodeKind::Modifier:
         return "modifier";
      case NodeKind::Operation:
         return "operation";
   }
   return "node";
}

/// \brief turns a node id into a GLSL identifier part: lowercase letters, digits and single underscores.
/// Double underscores are reserved in GLSL, so runs of them collapse.
std::string identifierToken(std::string_view id)
{
   std::string token;
   for (const auto c : id)
   {
      const auto valid = (std::isalnum(static_cast<unsigned char>(c)) != 0);
      const auto next = valid ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
      if ((next == '_') && (token.empty() || (token.back() == '_')))
      {
         continue;
      }
      token += next;
   }
   while (!token.empty() && (token.back() == '_'))
   {
      token.pop_back();
   }
   return token.empty() ? std::string("node") : token;
}

/// \brief writes a float so GLSL reads it as a float, short where that loses nothing.
std::string floatLiteral(float value)
{
   if (std::isnan(value))
   {
      value = 0.0f;
   }
   else if (std::isinf(value))
   {
      value = (value > 0.0f) ? large_literal : -large_literal;
   }

   char buffer[64];
   std::snprintf(buffer, sizeof(buffer), "%.*g", short_precision, value);
   if (std::strtof(buffer, nullptr) != value)
   {
      std::snprintf(buffer, sizeof(buffer), "%.*g", full_precision, value);
   }

   std::string text(buffer);
   if (text.find('.') == std::string::npos)
   {
      const auto exponent = text.find('e');
      if (exponent == std::string::npos)
      {
         text += ".0";
      }
      else
      {
         text.insert(exponent, ".0");
      }
   }
   return text;
}

std::string joined(const std::vector<std::string>& parts)
{
   std::string text;
   for (const auto& part : parts)
   {
      if (!text.empty())
      {
         text += ", ";
      }
      text += part;
   }
   return text;
}

/// \brief a node instance ready to call: its type and the GLSL expressions of its parameter values.
struct NodeCall
{
   const NodeType* type = nullptr;
   std::string arguments;  //!< ", a, b" after the fixed arguments; empty when the node has no parameters
};

/// \brief one combined child of a group: its id and how it joins the children before it.
struct GroupMember
{
   int id = 0;
   NodeCall operation;  //!< no type for the base
};

/// \brief builds the code for one scene; one instance per generateSceneCode call.
class SceneCodeBuilder
{
public:
   SceneCodeBuilder(const NodeLibrary& library, ParameterBinding binding) : _library(library), _binding(binding)
   {
   }

   GeneratedScene build(const Scene& scene)
   {
      const auto& root = scene.root();
      const auto root_included = emitObject(root);
      const auto root_name = std::to_string(root.id);

      std::string code;
      if (_binding == ParameterBinding::Live)
      {
         code += "layout(std430, binding = 0) readonly buffer SceneParameters\n{\n   float P[];\n};\n\n";
      }
      code += "struct Surface\n{\n   float distance;\n   vec3 color;\n   float roughness;\n   float metallic;\n   float object_id;\n};\n\n";
      code += preludeCode();
      code += libraryCode();
      code += _objects_code;
      code +=
         "float map(vec3 p)\n{\n   return " + (root_included ? ("obj_" + root_name + "(p)") : std::string(empty_distance)) + ";\n}\n\n";
      code += "Surface mapSurface(vec3 p)\n{\n   return " + (root_included ? ("objs_" + root_name + "(p)") : std::string(empty_surface)) +
              ";\n}\n";

      GeneratedScene result;
      result.code = std::move(code);
      result.parameters = std::move(_parameters);
      result.errors = std::move(_errors);
      return result;
   }

private:
   std::string preludeCode() const
   {
      // b's material shows by weight w; the id follows whichever operand's surface is closer,
      // so clicking a cut face selects the cutter
      std::string code =
         "Surface blendSurfaces(Surface a, Surface b, float d, float w)\n"
         "{\n"
         "   Surface s;\n"
         "   s.distance = d;\n"
         "   s.color = mix(a.color, b.color, w);\n"
         "   s.roughness = mix(a.roughness, b.roughness, w);\n"
         "   s.metallic = mix(a.metallic, b.metallic, w);\n"
         "   s.object_id = (abs(b.distance) < abs(a.distance)) ? b.object_id : a.object_id;\n"
         "   return s;\n"
         "}\n\n";

      if (_binding == ParameterBinding::Live)
      {
         std::vector<std::string> entries;
         for (auto i = 0; i < matrix_size; ++i)
         {
            entries.push_back("P[first + " + std::to_string(i) + "]");
         }
         code += "mat4 parameterMatrix(int first)\n{\n   return mat4(" + joined(entries) + ");\n}\n\n";
      }
      return code;
   }

   /// \brief returns the library code of every used node type with its entry functions renamed.
   std::string libraryCode() const
   {
      std::string code;
      for (const auto& [id, type] : _used_types)
      {
         code += "// " + std::string(kindName(type->kind)) + " " + id + "\n";
         code += renamedCode(*type);
         if (code.back() != '\n')
         {
            code += '\n';
         }
         code += '\n';
      }
      return code;
   }

   std::string entryFunctionName(const NodeType& type, const char* entry) const
   {
      return std::string(entryNamesFor(type.kind).prefix) + "_" + _tokens.at(type.id) + "_" + entry;
   }

   /// \brief renames the entry function definitions and appends the node's parameters to their argument lists.
   /// Helper functions keep their names; node files must give them unique ones.
   std::string renamedCode(const NodeType& type) const
   {
      std::vector<std::string> declarations;
      for (const auto& spec : type.parameters)
      {
         declarations.push_back(std::string(glslTypeName(spec.type)) + " " + spec.name);
      }
      const auto parameter_list = joined(declarations);

      auto code = type.code;
      for (const auto* entry : entryNamesFor(type.kind).entries)
      {
         // a return type in front tells a definition from a call
         const std::regex definition("\\b(float|vec3)(\\s+)" + std::string(entry) + "\\s*\\(([^)]*)\\)");
         std::string renamed;
         auto rest = code.cbegin();
         for (std::sregex_iterator it(code.cbegin(), code.cend(), definition), end; it != end; ++it)
         {
            const auto& match = *it;
            const auto fixed_arguments = match[3].str();
            const auto has_fixed_arguments = (fixed_arguments.find_first_not_of(" \t\r\n") != std::string::npos);
            const auto separator = (has_fixed_arguments && !parameter_list.empty()) ? ", " : "";
            renamed.append(rest, match[0].first);
            renamed +=
               match[1].str() + match[2].str() + entryFunctionName(type, entry) + "(" + fixed_arguments + separator + parameter_list + ")";
            rest = match[0].second;
         }
         renamed.append(rest, code.cend());
         code = std::move(renamed);
      }
      return code;
   }

   void addError(const SceneObject& object, const std::string& message)
   {
      _errors.push_back("object \"" + object.name + "\" (id " + std::to_string(object.id) + "): " + message);
   }

   /// \brief finds a node's type and checks it has the right kind; reports an error otherwise.
   const NodeType* resolve(const SceneObject& object, const NodeInstance& instance, NodeKind kind)
   {
      const auto* type = _library.find(instance.type_id);
      if (type == nullptr)
      {
         addError(object, "unknown " + std::string(kindName(kind)) + " \"" + instance.type_id + "\"");
         return nullptr;
      }
      if (type->kind != kind)
      {
         addError(object, "\"" + instance.type_id + "\" is not a " + kindName(kind));
         return nullptr;
      }
      const auto has_entry = (kind == NodeKind::Primitive) ? type->has_sdf : ((kind == NodeKind::Operation) ? type->has_combine : true);
      if (!has_entry)
      {
         addError(object, "\"" + instance.type_id + "\" has no entry function");
         return nullptr;
      }
      return type;
   }

   void markUsed(const NodeType& type)
   {
      if (_used_types.count(type.id) != 0)
      {
         return;
      }
      _used_types.emplace(type.id, &type);

      // two ids can give the same token (e.g. "a-b" and "a_b"); a number keeps their functions apart
      const std::string prefix = entryNamesFor(type.kind).prefix;
      const auto base = identifierToken(type.id);
      auto token = base;
      for (auto suffix = 2; _taken_tokens.count(prefix + token) != 0; ++suffix)
      {
         token = base + std::to_string(suffix);
      }
      _taken_tokens.insert(prefix + token);
      _tokens.emplace(type.id, token);
   }

   /// \brief returns the GLSL expression for one number: a slot in P[] (Live) or a literal (Baked).
   std::string number(float value)
   {
      if (_binding == ParameterBinding::Baked)
      {
         return floatLiteral(value);
      }
      const auto index = _parameters.size();
      _parameters.push_back(value);
      return "P[" + std::to_string(index) + "]";
   }

   std::string vector3(const glm::vec3& value)
   {
      const auto x = number(value.x);
      const auto y = number(value.y);
      const auto z = number(value.z);
      return "vec3(" + x + ", " + y + ", " + z + ")";
   }

   std::string parameterValue(const ParameterSpec& spec, glm::vec3 value)
   {
      if (spec.unit == ParameterUnit::Angle)
      {
         value = glm::radians(value);
      }
      switch (spec.type)
      {
         case ParameterType::Float:
            return number(value.x);
         case ParameterType::Vec2:
         {
            const auto x = number(value.x);
            const auto y = number(value.y);
            return "vec2(" + x + ", " + y + ")";
         }
         case ParameterType::Vec3:
            return vector3(value);
         case ParameterType::Bool:
         {
            const auto flag = (value.x != 0.0f);
            if (_binding == ParameterBinding::Baked)
            {
               return flag ? "1" : "0";
            }
            return "int(" + number(flag ? 1.0f : 0.0f) + ")";
         }
      }
      return number(value.x);
   }

   NodeCall makeCall(const NodeType& type, const NodeInstance& instance)
   {
      markUsed(type);
      NodeCall call;
      call.type = &type;
      for (auto i = 0u; i < type.parameters.size(); ++i)
      {
         const auto& spec = type.parameters[i];
         const auto value = (i < instance.values.size()) ? instance.values[i] : spec.default_value;
         call.arguments += ", " + parameterValue(spec, value);
      }
      return call;
   }

   /// \brief returns the expression for the object's local point, given the parent-space point p.
   std::string localPoint(const Transform& transform)
   {
      const auto inverse = glm::inverse(transform.toParent());
      if (_binding == ParameterBinding::Live)
      {
         const auto first = _parameters.size();
         for (auto column = 0; column < 4; ++column)
         {
            for (auto row = 0; row < 4; ++row)
            {
               _parameters.push_back(inverse[column][row]);
            }
         }
         return "(parameterMatrix(" + std::to_string(first) + ") * vec4(p, 1.0)).xyz";
      }

      // baked code is read by people, so the common cases stay short
      const auto linear = glm::mat3(inverse);
      const auto offset = glm::vec3(inverse[3]);
      if (linear == glm::mat3(1.0f))
      {
         return (offset == glm::vec3(0.0f)) ? std::string("p") : ("p - " + vector3(-offset));
      }
      std::vector<std::string> entries;
      for (auto column = 0; column < 3; ++column)
      {
         for (auto row = 0; row < 3; ++row)
         {
            entries.push_back(floatLiteral(linear[column][row]));
         }
      }
      return "mat3(" + joined(entries) + ") * p + " + vector3(offset);
   }

   /// \brief returns the factor that corrects the distance for the object's scale; nothing when baked and unscaled.
   std::optional<std::string> scaleFactor(const Transform& transform)
   {
      const auto scale = glm::abs(transform.scale);
      const auto factor = std::min(scale.x, std::min(scale.y, scale.z));
      if ((_binding == ParameterBinding::Baked) && (factor == 1.0f))
      {
         return std::nullopt;
      }
      return number(factor);
   }

   /// \brief collects the visible children of a group that are not left out, emitting their functions on the way.
   std::vector<GroupMember> emitMembers(const SceneObject& group)
   {
      std::vector<GroupMember> members;
      for (const auto& child : group.children)
      {
         if (!child.visible)
         {
            continue;
         }
         // the base's operation is never used, so only later children need a valid one
         const NodeType* operation_type = nullptr;
         if (!members.empty())
         {
            operation_type = resolve(child, child.operation, NodeKind::Operation);
            if (operation_type == nullptr)
            {
               continue;
            }
         }
         if (!emitObject(child))
         {
            continue;
         }
         GroupMember member;
         member.id = child.id;
         if (operation_type != nullptr)
         {
            member.operation = makeCall(*operation_type, child.operation);
         }
         members.push_back(std::move(member));
      }
      return members;
   }

   /// \brief returns the statements that fold a group's members into d and s.
   std::pair<std::string, std::string> groupBodies(const std::vector<GroupMember>& members, const std::string& point) const
   {
      const auto base = std::to_string(members.front().id);
      auto distance_body = "   float d = obj_" + base + "(" + point + ");\n";
      auto surface_body = "   Surface s = objs_" + base + "(" + point + ");\n";
      for (auto i = 1u; i < members.size(); ++i)
      {
         const auto child = std::to_string(members[i].id);
         const auto& operation = members[i].operation;
         const auto combine = entryFunctionName(*operation.type, "combine");
         distance_body += "   d = " + combine + "(d, obj_" + child + "(" + point + ")" + operation.arguments + ");\n";

         const auto operand = "c" + child;
         std::string weight;
         if (operation.type->has_weight)
         {
            weight = entryFunctionName(*operation.type, "weight") + "(s.distance, " + operand + ".distance" + operation.arguments + ")";
         }
         else if (operation.type->mode == BooleanMode::Union)
         {
            weight = "((" + operand + ".distance < s.distance) ? 1.0 : 0.0)";
         }
         else
         {
            // cut faces keep the look of the shape being cut
            weight = "0.0";
         }
         surface_body += "   Surface " + operand + " = objs_" + child + "(" + point + ");\n";
         surface_body += "   s = blendSurfaces(s, " + operand + ", " + combine + "(s.distance, " + operand + ".distance" +
                         operation.arguments + "), " + weight + ");\n";
      }
      return {distance_body, surface_body};
   }

   /// \brief emits the functions of an object and of the objects below it.
   /// \return false when the object is left out (unknown node type); errors say why
   bool emitObject(const SceneObject& object)
   {
      std::vector<std::pair<const NodeType*, const NodeInstance*>> modifiers;
      for (const auto& modifier : object.modifiers)
      {
         if (!modifier.enabled)
         {
            continue;
         }
         const auto* type = resolve(object, modifier, NodeKind::Modifier);
         if (type == nullptr)
         {
            return false;
         }
         modifiers.emplace_back(type, &modifier);
      }

      const auto is_shape = (object.kind == SceneObject::Kind::Shape);
      const NodeType* shape_type = nullptr;
      std::vector<GroupMember> members;
      if (is_shape)
      {
         shape_type = resolve(object, object.shape, NodeKind::Primitive);
         if (shape_type == nullptr)
         {
            return false;
         }
      }
      else
      {
         members = emitMembers(object);
      }

      const auto name = std::to_string(object.id);
      if (!is_shape && members.empty())
      {
         _objects_code += "float obj_" + name + "(vec3 p)\n{\n   return " + empty_distance + ";\n}\n\n";
         _objects_code += "Surface objs_" + name + "(vec3 p)\n{\n   return " + empty_surface + ";\n}\n\n";
         return true;
      }

      // levels[n] is the local point, levels[i] the point after modifier i warped it; adjusts see the point before their warp
      const auto count = modifiers.size();
      std::vector<NodeCall> calls;
      for (const auto& [type, instance] : modifiers)
      {
         calls.push_back(makeCall(*type, *instance));
      }
      std::vector<std::string> levels(count + 1);
      levels[count] = "q" + std::to_string(count);
      auto points = "   vec3 " + levels[count] + " = " + localPoint(object.transform) + ";\n";
      for (auto i = count; i-- > 0;)
      {
         if (!calls[i].type->has_warp)
         {
            levels[i] = levels[i + 1];
            continue;
         }
         levels[i] = "q" + std::to_string(i);
         points +=
            "   vec3 " + levels[i] + " = " + entryFunctionName(*calls[i].type, "warp") + "(" + levels[i + 1] + calls[i].arguments + ");\n";
      }

      std::string distance_body;
      std::string surface_body;
      if (is_shape)
      {
         const auto shape_call = makeCall(*shape_type, object.shape);
         const auto evaluation = entryFunctionName(*shape_type, "sdf") + "(" + levels[0] + shape_call.arguments + ")";
         const auto color = vector3(object.material.color);
         const auto roughness = number(object.material.roughness);
         const auto metallic = number(object.material.metallic);
         distance_body = "   float d = " + evaluation + ";\n";
         surface_body = "   Surface s = Surface(" + evaluation + ", " + color + ", " + roughness + ", " + metallic + ", " +
                        floatLiteral(static_cast<float>(object.id)) + ");\n";
      }
      else
      {
         std::tie(distance_body, surface_body) = groupBodies(members, levels[0]);
      }

      for (auto i = 0u; i < count; ++i)
      {
         if (!calls[i].type->has_adjust)
         {
            continue;
         }
         const auto adjust = entryFunctionName(*calls[i].type, "adjust");
         distance_body += "   d = " + adjust + "(d, " + levels[i + 1] + calls[i].arguments + ");\n";
         surface_body += "   s.distance = " + adjust + "(s.distance, " + levels[i + 1] + calls[i].arguments + ");\n";
      }

      if (const auto factor = scaleFactor(object.transform))
      {
         distance_body += "   d *= " + *factor + ";\n";
         surface_body += "   s.distance *= " + *factor + ";\n";
      }

      _objects_code += "float obj_" + name + "(vec3 p)\n{\n" + points + distance_body + "   return d;\n}\n\n";
      _objects_code += "Surface objs_" + name + "(vec3 p)\n{\n" + points + surface_body + "   return s;\n}\n\n";
      return true;
   }

   const NodeLibrary& _library;
   ParameterBinding _binding;
   std::map<std::string, const NodeType*> _used_types;  //!< sorted by id, so the code order depends on structure only
   std::map<std::string, std::string> _tokens;          //!< node id -> identifier token in function names
   std::set<std::string> _taken_tokens;
   std::string _objects_code;
   std::vector<float> _parameters;
   std::vector<std::string> _errors;
};
}  // namespace

GeneratedScene generateSceneCode(const Scene& scene, const NodeLibrary& library, ParameterBinding binding)
{
   SceneCodeBuilder builder(library, binding);
   return builder.build(scene);
}
