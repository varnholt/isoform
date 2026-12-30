#include "core/nodeedit.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <regex>
#include <sstream>
#include <utility>

namespace
{
constexpr int node_source = 77;  // the source number of marked code in compiler messages; the rest of a shader has 0
constexpr std::size_t max_messages = 20;

constexpr std::array<std::string_view, 74> glsl_functions{
   "abs",
   "acos",
   "acosh",
   "all",
   "any",
   "asin",
   "asinh",
   "atan",
   "atanh",
   "ceil",
   "clamp",
   "cos",
   "cosh",
   "cross",
   "dFdx",
   "dFdy",
   "degrees",
   "determinant",
   "distance",
   "dot",
   "equal",
   "exp",
   "exp2",
   "faceforward",
   "floor",
   "fract",
   "fwidth",
   "greaterThan",
   "greaterThanEqual",
   "inverse",
   "inversesqrt",
   "isinf",
   "isnan",
   "length",
   "lessThan",
   "lessThanEqual",
   "log",
   "log2",
   "matrixCompMult",
   "max",
   "min",
   "mix",
   "mod",
   "modf",
   "normalize",
   "not",
   "notEqual",
   "outerProduct",
   "pow",
   "radians",
   "reflect",
   "refract",
   "round",
   "roundEven",
   "sign",
   "sin",
   "sinh",
   "smoothstep",
   "sqrt",
   "step",
   "tan",
   "tanh",
   "texelFetch",
   "texture",
   "textureGrad",
   "textureLod",
   "textureSize",
   "transpose",
   "trunc",
   "uintBitsToFloat",
   "floatBitsToInt",
   "floatBitsToUint",
   "intBitsToFloat",
   "fma"
};

constexpr std::array<std::string_view, 58> reserved_words{
   "attribute", "bool",      "break",     "buffer", "bvec2",  "bvec3",    "bvec4",     "case",   "centroid",  "const",
   "continue",  "default",   "discard",   "do",     "double", "else",     "false",     "flat",   "float",     "for",
   "highp",     "if",        "in",        "inout",  "input",  "int",      "invariant", "ivec2",  "ivec3",     "ivec4",
   "layout",    "lowp",      "mat2",      "mat3",   "mat4",   "mediump",  "out",       "output", "precision", "return",
   "sample",    "sampler2D", "sampler3D", "shared", "smooth", "struct",   "switch",    "true",   "uint",      "uniform",
   "varying",   "vec2",      "vec3",      "vec4",   "void",   "volatile", "while",     "filter"
};

bool isWordCharacter(char c)
{
   return (std::isalnum(static_cast<unsigned char>(c)) != 0) || (c == '_');
}

/// \brief calls visit(start, end) for every word of the code that is not a member after a '.'.
void forEachWord(const std::string& code, const std::function<void(std::size_t, std::size_t)>& visit)
{
   for (std::size_t at = 0; at < code.size();)
   {
      if (!isWordCharacter(code[at]))
      {
         ++at;
         continue;
      }
      auto end = at;
      while ((end < code.size()) && isWordCharacter(code[end]))
      {
         ++end;
      }
      if ((at == 0) || (code[at - 1] != '.'))
      {
         visit(at, end);
      }
      at = end;
   }
}

bool usesWord(const std::string& code, std::string_view word)
{
   bool found = false;
   forEachWord(code, [&](auto start, auto end) { found = found || (std::string_view(code).substr(start, end - start) == word); });
   return found;
}

/// \brief gives every drawing target its parameter's new index; negative ones go, and steps left without a value too.
void remapCreation(NodeType& type, const std::vector<int>& new_index)
{
   const auto remap = [&](std::vector<ParameterTarget>& targets)
   {
      for (auto& target : targets)
      {
         target.parameter = new_index[static_cast<std::size_t>(target.parameter)];
      }
      std::erase_if(targets, [](const auto& target) { return target.parameter < 0; });
   };
   for (auto& step : type.creation)
   {
      remap(step.targets);
      remap(step.second_targets);
   }
   nodeedit::tidyCreation(type);
}

ParameterSpec makeSpec(ParameterType type, ParameterUnit unit, const glm::vec3& value, float low, float high)
{
   ParameterSpec spec;
   spec.type = type;
   spec.unit = unit;
   spec.default_value = value;
   spec.min_value = low;
   spec.max_value = high;
   return spec;
}

template <typename Object>
void forEachInstance(Object& object, const auto& visit)
{
   visit(object.shape);
   visit(object.operation);
   for (auto& modifier : object.modifiers)
   {
      visit(modifier);
      for (auto& pattern : modifier.pattern)
      {
         visit(pattern);
      }
   }
   for (auto& layer : object.material)
   {
      visit(layer.look);
      visit(layer.mask);
      visit(layer.bump.pattern);
   }
   for (auto& child : object.children)
   {
      forEachInstance(child, visit);
   }
}

/// \brief returns for each new parameter the old one it continues, or -1. One that only changed its name in place counts.
std::vector<int> continuedParameters(const NodeType& before, const NodeType& after)
{
   std::vector<int> result;
   const bool same_count = (before.parameters.size() == after.parameters.size());
   for (std::size_t i = 0; i < after.parameters.size(); ++i)
   {
      const auto& spec = after.parameters[i];
      int old = before.parameterIndex(spec.name);
      if ((old < 0) && same_count && (after.parameterIndex(before.parameters[i].name) < 0))
      {
         old = static_cast<int>(i);
      }
      const bool fits = (old >= 0) && (before.parameters[static_cast<std::size_t>(old)].type == spec.type) &&
                        (before.parameters[static_cast<std::size_t>(old)].unit == spec.unit);
      result.push_back(fits ? old : -1);
   }
   return result;
}
}  // namespace

const std::vector<nodeedit::ParameterTemplate>& nodeedit::parameterTemplates()
{
   constexpr float infinite = std::numeric_limits<float>::infinity();
   static const std::vector<ParameterTemplate> templates{
      {"Length", makeSpec(ParameterType::Float, ParameterUnit::Length, {10.0f, 0.0f, 0.0f}, 0.0f, infinite)},
      {"Angle", makeSpec(ParameterType::Float, ParameterUnit::Angle, {45.0f, 0.0f, 0.0f}, 0.0f, 360.0f)},
      {"Number", makeSpec(ParameterType::Float, ParameterUnit::Scalar, {0.5f, 0.0f, 0.0f}, 0.0f, 1.0f)},
      {"Whole number", makeSpec(ParameterType::Float, ParameterUnit::Count, {4.0f, 0.0f, 0.0f}, 1.0f, 100.0f)},
      {"On / off", makeSpec(ParameterType::Bool, ParameterUnit::Scalar, {1.0f, 0.0f, 0.0f}, -infinite, infinite)},
      {"Colour", makeSpec(ParameterType::Vec3, ParameterUnit::Color, {0.8f, 0.3f, 0.2f}, 0.0f, 1.0f)},
      {"Size in 2D (x, y)", makeSpec(ParameterType::Vec2, ParameterUnit::Length, {10.0f, 10.0f, 0.0f}, 0.0f, infinite)},
      {"Size in 3D (x, y, z)", makeSpec(ParameterType::Vec3, ParameterUnit::Length, {10.0f, 10.0f, 10.0f}, 0.0f, infinite)},
   };
   return templates;
}

std::span<const std::string_view> nodeedit::glslFunctions()
{
   static const auto sorted = []
   {
      auto names = glsl_functions;
      std::ranges::sort(names);
      return names;
   }();
   return sorted;
}

std::string nodeedit::parameterNameProblem(const NodeType& type, std::string_view name, int renamed)
{
   const std::string quoted = "\"" + std::string(name) + "\"";
   if (name.empty())
   {
      return "Give it a name for the code.";
   }
   if ((std::isdigit(static_cast<unsigned char>(name.front())) != 0) || !std::ranges::all_of(name, isWordCharacter) ||
       name.starts_with("gl_") || (name.find("__") != std::string_view::npos))
   {
      return "A name in the code has only letters, digits and single underscores, and starts with a letter.";
   }
   const int known = type.parameterIndex(name);
   if ((known >= 0) && (known != renamed))
   {
      return "There is already a parameter called " + quoted + ".";
   }
   const auto is = [name](std::string_view word) { return word == name; };
   constexpr std::array<std::string_view, 6> node_words{"sdf", "material", "p", "info", "map", "Look"};
   if (std::ranges::any_of(glsl_functions, is) || std::ranges::any_of(reserved_words, is) || std::ranges::any_of(node_words, is))
   {
      return quoted + " already means something in the code. Try " + std::string(name) + "_size or another word.";
   }
   if ((renamed >= 0) && (known != renamed) && usesWord(type.code, name))
   {
      return "The code already uses " + quoted + " for something else.";
   }
   return {};
}

void nodeedit::addParameter(NodeType& type, ParameterSpec spec, const std::string& name)
{
   spec.name = name;
   spec.label = name;
   std::ranges::replace(spec.label, '_', ' ');
   spec.label.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(spec.label.front())));
   type.parameters.push_back(std::move(spec));
}

void nodeedit::renameParameter(NodeType& type, int index, const std::string& name)
{
   auto& spec = type.parameters.at(static_cast<std::size_t>(index));
   std::string code;
   std::size_t copied = 0;
   forEachWord(
      type.code,
      [&](auto start, auto end)
      {
         if (std::string_view(type.code).substr(start, end - start) == spec.name)
         {
            code += type.code.substr(copied, start - copied) + name;
            copied = end;
         }
      }
   );
   type.code = code + type.code.substr(copied);
   spec.name = name;
}

void nodeedit::removeParameter(NodeType& type, int index)
{
   std::vector<int> new_index;
   for (int i = 0; i < static_cast<int>(type.parameters.size()); ++i)
   {
      new_index.push_back((i == index) ? -1 : ((i > index) ? (i - 1) : i));
   }
   type.parameters.erase(type.parameters.begin() + index);
   remapCreation(type, new_index);
}

void nodeedit::moveParameter(NodeType& type, int index, int to)
{
   std::vector<int> order;
   for (int i = 0; i < static_cast<int>(type.parameters.size()); ++i)
   {
      order.push_back(i);
   }
   order.erase(order.begin() + index);
   order.insert(order.begin() + to, index);
   std::vector<ParameterSpec> parameters;
   std::vector<int> new_index(order.size());
   for (std::size_t i = 0; i < order.size(); ++i)
   {
      parameters.push_back(type.parameters[static_cast<std::size_t>(order[i])]);
      new_index[static_cast<std::size_t>(order[i])] = static_cast<int>(i);
   }
   type.parameters = std::move(parameters);
   remapCreation(type, new_index);
}

void nodeedit::tidyCreation(NodeType& type)
{
   std::erase_if(
      type.creation,
      [](const auto& step) { return step.targets.empty() || ((step.kind == CreationStepKind::Base) && step.second_targets.empty()); }
   );
   const auto starts = [](CreationStepKind kind)
   { return (kind == CreationStepKind::Base) || (kind == CreationStepKind::Radius) || (kind == CreationStepKind::Diameter); };
   if (!type.creation.empty() && !starts(type.creation.front().kind))
   {
      type.creation.clear();  // drawing starts with a drag on the floor; without one a click places the shape
   }
   bool has_radius = false;
   std::erase_if(
      type.creation,
      [&](const auto& step)
      {
         has_radius = has_radius || (step.kind == CreationStepKind::Radius);
         return (step.kind == CreationStepKind::Ring) && !has_radius;
      }
   );
}

std::string nodeedit::withLineMarks(const std::string& code)
{
   std::string marked;
   auto line_number = 1;
   auto depth = 0;  // of braces and parentheses
   bool in_comment = false;
   bool continues = false;  // the line before ended in a backslash
   for (std::size_t start = 0; start < code.size(); ++line_number)
   {
      const auto end = std::min(code.find('\n', start), code.size());
      const std::string_view line = std::string_view(code).substr(start, end - start);
      // only between functions: a directive inside a macro call or a comment would change what the code means
      if ((depth == 0) && !in_comment && !continues)
      {
         marked += "#line " + std::to_string(line_number) + " " + std::to_string(node_source) + "\n";
      }
      for (std::size_t at = 0; at < line.size(); ++at)
      {
         const auto pair = line.substr(at, 2);
         if (in_comment)
         {
            if (pair == "*/")
            {
               in_comment = false;
               ++at;
            }
         }
         else if (pair == "//")
         {
            break;
         }
         else if (pair == "/*")
         {
            in_comment = true;
            ++at;
         }
         else if ((line[at] == '{') || (line[at] == '('))
         {
            ++depth;
         }
         else if ((line[at] == '}') || (line[at] == ')'))
         {
            --depth;
         }
      }
      const auto last = line.find_last_not_of(" \t\r");
      continues = (last != std::string_view::npos) && (line[last] == '\\');
      marked += line;
      marked += '\n';
      start = end + 1;
   }
   return marked + "#line 1 0\n";
}

std::vector<nodeedit::CompileMessage> nodeedit::compileMessages(const std::string& log, const std::string& id)
{
   // NVIDIA "77(3) : error C1008: ...", Mesa "77:3(12): error: ...", AMD and Intel "ERROR: 77:3: ..."
   static const std::regex located(R"(^\s*(?:(ERROR|WARNING):\s*)?(\d+)(?:\((\d+)\)|:(\d+)(?:\(\d+\))?)\s*:\s*(.*?)\s*$)");
   static const std::regex severity(R"(^(error|warning)\s*(?:C\d+|\(#\d+\))?\s*:?\s*)", std::regex::icase);
   const std::regex generated("\\b(?:[a-z0-9]+_)?" + id + "_(?=\\w)");
   std::vector<CompileMessage> messages;
   std::string first_error;
   std::istringstream lines(log);
   for (std::string line; std::getline(lines, line);)
   {
      std::smatch match;
      if (!std::regex_match(line, match, located))
      {
         continue;
      }
      auto text = match[5].str();
      std::smatch kind;
      bool warning = (match[1].str() == "WARNING");
      if (std::regex_search(text, kind, severity))
      {
         warning = warning || (std::tolower(static_cast<unsigned char>(kind[1].str().front())) == 'w');
         text = kind.suffix().str();
      }
      if (warning)
      {
         continue;
      }
      text = std::regex_replace(text, generated, "");
      if (first_error.empty())
      {
         first_error = text;
      }
      // a runaway number is not a line of this code
      const auto number = [](const std::string& digits) { return (digits.size() < 8) ? std::stoi(digits) : 0; };
      if ((number(match[2].str()) == node_source) && (messages.size() < max_messages))
      {
         messages.push_back({number(match[3].matched ? match[3].str() : match[4].str()), text});
      }
   }
   if (messages.empty() && !log.empty())
   {
      messages.push_back({0, first_error.empty() ? log : first_error});
   }
   return messages;
}

bool nodeedit::isUsed(const Scene& scene, std::string_view type_id)
{
   bool used = false;
   forEachInstance(scene.root(), [&](const NodeInstance& instance) { used = used || (instance.type_id == type_id); });
   return used;
}

void nodeedit::matchParameters(Scene& scene, const NodeType& before, const NodeType& after)
{
   const auto continued = continuedParameters(before, after);
   forEachInstance(
      scene.root(),
      [&](NodeInstance& instance)
      {
         if (instance.type_id != after.id)
         {
            return;
         }
         std::vector<glm::vec3> values;
         for (std::size_t i = 0; i < continued.size(); ++i)
         {
            const auto old = static_cast<std::size_t>(continued[i]);
            const bool kept = (continued[i] >= 0) && (old < instance.values.size());
            values.push_back(clampToSpec(after.parameters[i], kept ? instance.values[old] : after.parameters[i].default_value));
         }
         instance.values = std::move(values);
      }
   );
}
