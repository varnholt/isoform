#include "core/nodetype.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <locale>
#include <regex>
#include <sstream>
#include <version>

namespace
{
constexpr std::string_view header_prefix = "// @";
constexpr std::string_view whitespace = " \t\r\n";
constexpr std::string_view default_blend = "sharp";

bool isIdentifier(std::string_view text)
{
   if (text.empty() || (std::isdigit(static_cast<unsigned char>(text.front())) != 0))
   {
      return false;
   }
   for (const auto c : text)
   {
      if ((std::isalnum(static_cast<unsigned char>(c)) == 0) && (c != '_'))
      {
         return false;
      }
   }
   return true;
}

std::string_view trim(std::string_view text)
{
   const auto first = text.find_first_not_of(whitespace);
   if (first == std::string_view::npos)
   {
      return {};
   }
   const auto last = text.find_last_not_of(whitespace);
   return text.substr(first, last - first + 1);
}

/// splits at spaces; double quotes group words, so label="Text with spaces" stays one token
bool tokenize(std::string_view text, std::vector<std::string>& tokens, std::string& error)
{
   std::string current;
   auto in_quotes = false;
   auto has_token = false;
   for (const auto c : text)
   {
      if (c == '"')
      {
         in_quotes = !in_quotes;
         has_token = true;
      }
      else if (!in_quotes && ((c == ' ') || (c == '\t')))
      {
         if (has_token)
         {
            tokens.push_back(current);
            current.clear();
            has_token = false;
         }
      }
      else
      {
         current += c;
         has_token = true;
      }
   }
   if (in_quotes)
   {
      error = "missing closing quote";
      return false;
   }
   if (has_token)
   {
      tokens.push_back(current);
   }
   return true;
}

bool parseFloat(std::string_view text, float& value)
{
#if defined(__cpp_lib_to_chars)
   const auto* end = text.data() + text.size();
   const auto result = std::from_chars(text.data(), end, value);
   return (result.ec == std::errc()) && (result.ptr == end);
#else
   // Apple's standard library cannot read floats with from_chars yet; a stream with the classic locale reads them
   // the same way, with '.' as the decimal point whatever the user's locale
   if (text.empty() || (std::isspace(static_cast<unsigned char>(text.front())) != 0) || (text.front() == '+'))
   {
      return false;
   }
   std::istringstream stream{std::string(text)};
   stream.imbue(std::locale::classic());
   stream >> std::noskipws >> value;
   return !stream.fail() && (stream.peek() == std::char_traits<char>::eof());
#endif
}

std::optional<ParameterType> parseType(std::string_view text)
{
   if (text == "float")
   {
      return ParameterType::Float;
   }
   if (text == "vec2")
   {
      return ParameterType::Vec2;
   }
   if (text == "vec3")
   {
      return ParameterType::Vec3;
   }
   if (text == "bool")
   {
      return ParameterType::Bool;
   }
   if (text == "points")
   {
      return ParameterType::Points;
   }
   if (text == "balls")
   {
      return ParameterType::Balls;
   }
   if (text == "text")
   {
      return ParameterType::Text;
   }
   return std::nullopt;
}

std::optional<ParameterUnit> parseUnit(std::string_view text)
{
   if (text == "length")
   {
      return ParameterUnit::Length;
   }
   if (text == "angle")
   {
      return ParameterUnit::Angle;
   }
   if (text == "scalar")
   {
      return ParameterUnit::Scalar;
   }
   if (text == "count")
   {
      return ParameterUnit::Count;
   }
   if (text == "color")
   {
      return ParameterUnit::Color;
   }
   return std::nullopt;
}

std::optional<BooleanMode> parseMode(std::string_view text)
{
   if (text == "union")
   {
      return BooleanMode::Union;
   }
   if (text == "subtract")
   {
      return BooleanMode::Subtract;
   }
   if (text == "intersect")
   {
      return BooleanMode::Intersect;
   }
   return std::nullopt;
}

std::string defaultLabel(std::string_view name)
{
   std::string label(name);
   for (auto& c : label)
   {
      if (c == '_')
      {
         c = ' ';
      }
   }
   if (!label.empty())
   {
      label.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(label.front())));
   }
   return label;
}

/// parses "name type unit default... key=value..."
bool parseParameter(std::string_view text, ParameterSpec& spec, std::string& error)
{
   constexpr auto name_type_unit_count = 3u;

   std::vector<std::string> tokens;
   if (!tokenize(text, tokens, error))
   {
      return false;
   }
   if (tokens.size() < name_type_unit_count)
   {
      error = "@param needs a name, a type and a unit";
      return false;
   }

   spec.name = tokens[0];
   if (!isIdentifier(spec.name))
   {
      error = "parameter name '" + spec.name + "' is not a valid identifier";
      return false;
   }
   const auto type = parseType(tokens[1]);
   if (!type)
   {
      error = "unknown parameter type '" + tokens[1] + "' (expected float, vec2, vec3, bool, points, balls or text)";
      return false;
   }
   spec.type = *type;
   const auto unit = parseUnit(tokens[2]);
   if (!unit)
   {
      error = "unknown unit '" + tokens[2] + "' (expected length, angle, scalar, count or color)";
      return false;
   }
   spec.unit = *unit;
   spec.label = defaultLabel(spec.name);

   const auto components = componentCount(spec.type);
   const auto is_list = isListType(spec.type);
   const auto max_count = (spec.type == ParameterType::Balls) ? max_skeleton_balls : max_list_points;
   const auto max_defaults = is_list ? (components * max_count) : components;
   std::vector<float> defaults;
   for (auto i = name_type_unit_count; i < tokens.size(); ++i)
   {
      const auto& token = tokens[i];
      const auto equals = token.find('=');
      if ((equals == std::string::npos) && (spec.type == ParameterType::Text))
      {
         spec.default_text = token;  // the quoted text a new node starts with
         continue;
      }
      if (equals == std::string::npos)
      {
         if (static_cast<int>(defaults.size()) == max_defaults)
         {
            error = "parameter '" + spec.name + "' has more than " + std::to_string(max_defaults) + " default value(s)";
            return false;
         }
         auto number = 0.0f;
         if (!parseFloat(token, number))
         {
            error = "default value '" + token + "' of parameter '" + spec.name + "' is not a number";
            return false;
         }
         defaults.push_back(number);
         continue;
      }

      const auto key = token.substr(0, equals);
      const auto value = token.substr(equals + 1);
      if (key == "label")
      {
         spec.label = value;
      }
      else if ((key == "min") || (key == "max"))
      {
         auto& target = (key == "min") ? spec.min_value : spec.max_value;
         if (!parseFloat(value, target))
         {
            error = key + " of parameter '" + spec.name + "' is not a number: '" + value + "'";
            return false;
         }
      }
      else if (key == "step")
      {
         if (!parseFloat(value, spec.step) || !(spec.step > 0.0f))
         {
            error = "step of parameter '" + spec.name + "' is not a positive number: '" + value + "'";
            return false;
         }
      }
      else if (key == "choices")
      {
         // choices=Value|Gradient|Cells names the values 0, 1 and 2 of a count
         spec.choices.clear();
         for (std::size_t start = 0; start <= value.size();)
         {
            const auto end = std::min(value.find('|', start), value.size());
            spec.choices.push_back(value.substr(start, end - start));
            start = end + 1;
         }
         if ((spec.unit != ParameterUnit::Count) || (spec.type != ParameterType::Float) ||
             std::ranges::any_of(spec.choices, [](const std::string& choice) { return choice.empty(); }))
         {
            error = "choices of parameter '" + spec.name + "' need a float count and names separated by |";
            return false;
         }
         spec.min_value = 0.0f;
         spec.max_value = static_cast<float>(spec.choices.size() - 1);
      }
      else
      {
         error = "unknown option '" + key + "' on parameter '" + spec.name + "' (expected min, max, step, label or choices)";
         return false;
      }
   }

   const auto default_count = static_cast<int>(defaults.size());
   if (spec.type == ParameterType::Text)
   {
      return true;
   }
   if (spec.type == ParameterType::Balls)
   {
      // x, y, z, radius and parent index per ball
      if ((default_count % components != 0) || (default_count < components * min_skeleton_balls))
      {
         error = "parameter '" + spec.name + "' needs at least " + std::to_string(min_skeleton_balls) +
                 " default ball(s) of 5 numbers each (x y z radius parent), found " + std::to_string(default_count) + " numbers";
         return false;
      }
      std::vector<SkeletonBall> balls;
      for (auto i = 0; i < default_count; i += components)
      {
         balls.push_back({{defaults[i], defaults[i + 1], defaults[i + 2]}, defaults[i + 3], static_cast<int>(std::lround(defaults[i + 4]))}
         );
      }
      spec.default_balls = skeleton::clampBalls(balls, balls);
      return true;
   }
   if (is_list)
   {
      // x, y and corner rounding per point
      if ((default_count % components != 0) || (default_count < components * min_list_points))
      {
         error = "parameter '" + spec.name + "' needs at least " + std::to_string(min_list_points) +
                 " default points of 3 numbers each (x y rounding), found " + std::to_string(default_count) + " numbers";
         return false;
      }
      for (auto i = 0; i < default_count; i += components)
      {
         spec.default_points.emplace_back(defaults[i], defaults[i + 1], defaults[i + 2]);
      }
      return true;
   }
   if (default_count != components)
   {
      error =
         "parameter '" + spec.name + "' needs " + std::to_string(components) + " default value(s), found " + std::to_string(default_count);
      return false;
   }
   for (auto i = 0; i < components; ++i)
   {
      spec.default_value[i] = defaults[i];
   }
   if (spec.min_value > spec.max_value)
   {
      error = "parameter '" + spec.name + "' has min greater than max";
      return false;
   }
   return true;
}

/// true when the code defines "<return_type> <name>(" at the start of a statement, not just calls it
bool definesFunction(const std::string& code, const char* return_type, const char* name)
{
   const std::regex pattern(std::string(R"((^|[\n;}])[ \t]*)") + return_type + R"(\s+)" + name + R"(\s*\()");
   return std::regex_search(code, pattern);
}

std::string located(std::string_view origin, int line, const std::string& message)
{
   return std::string(origin) + ":" + std::to_string(line) + ": " + message;
}

std::string unlocated(std::string_view origin, const std::string& message)
{
   return std::string(origin) + ": " + message;
}

/// \brief reads "<material> <parameter>=<number or r,g,b> ..." into look.
bool parseDefaultLook(std::string_view text, DefaultLook& look)
{
   std::istringstream words{std::string(text)};
   std::string word;
   if (!(words >> look.material) || !isIdentifier(look.material))
   {
      return false;
   }
   while (words >> word)
   {
      const auto equals = word.find('=');
      if (equals == std::string::npos)
      {
         return false;
      }
      std::istringstream numbers(word.substr(equals + 1));
      std::string number;
      glm::vec3 value(0.0f);
      int count = 0;
      while (std::getline(numbers, number, ','))
      {
         if ((count == 3) || !parseFloat(number, value[count]))
         {
            return false;
         }
         ++count;
      }
      if ((count != 1) && (count != 3))
      {
         return false;
      }
      look.values[word.substr(0, equals)] = value;
   }
   return true;
}

/// \brief reads "strength=<mm> detail=<mm>" (both optional, in any order) into relief.
bool parseDefaultRelief(std::string_view text, DefaultRelief& relief)
{
   std::istringstream words{std::string(text)};
   std::string word;
   while (words >> word)
   {
      const auto equals = word.find('=');
      const auto key = word.substr(0, equals);
      float value = 0.0f;
      if ((equals == std::string::npos) || !parseFloat(std::string_view(word).substr(equals + 1), value))
      {
         return false;
      }
      if (key == "strength")
      {
         relief.strength = value;
      }
      else if ((key == "detail") && (value > 0.0f))
      {
         relief.detail = value;
      }
      else
      {
         return false;
      }
   }
   return true;
}

/// \brief reads "<pattern> strength=<mm> shade=<0..1>" (the keys optional, in any order) into bump.
bool parseDefaultBump(std::string_view text, DefaultBump& bump)
{
   std::vector<std::string_view> words;
   for (std::size_t position = 0; position < text.size();)
   {
      const auto start = text.find_first_not_of(" \t", position);
      if (start == std::string_view::npos)
      {
         break;
      }
      const auto end = std::min(text.find_first_of(" \t", start), text.size());
      words.push_back(text.substr(start, end - start));
      position = end;
   }
   if (words.empty() || !isIdentifier(words.front()))
   {
      return false;
   }
   bump.pattern = words.front();
   for (std::size_t i = 1; i < words.size(); ++i)
   {
      const auto equals = words[i].find('=');
      if (equals == std::string_view::npos)
      {
         return false;
      }
      const auto key = words[i].substr(0, equals);
      float value = 0.0f;
      if (!parseFloat(words[i].substr(equals + 1), value))
      {
         return false;
      }
      if (key == "strength")
      {
         bump.strength = value;
      }
      else if ((key == "shade") && (value >= 0.0f) && (value <= 1.0f))
      {
         bump.shade = value;
      }
      else
      {
         return false;
      }
   }
   return true;
}
}  // namespace

bool NodeType::isProfileModifier() const
{
   return (kind == NodeKind::Modifier) && (has_warp2d || has_adjust2d);
}

bool NodeType::isLift() const
{
   return (kind == NodeKind::Modifier) && has_lift;
}

int NodeType::parameterIndex(std::string_view parameter_name) const
{
   for (auto i = 0u; i < parameters.size(); ++i)
   {
      if (parameters[i].name == parameter_name)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int NodeType::ballListIndex() const
{
   for (auto i = 0u; i < parameters.size(); ++i)
   {
      if (parameters[i].type == ParameterType::Balls)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int NodeType::textIndex() const
{
   for (auto i = 0u; i < parameters.size(); ++i)
   {
      if (parameters[i].type == ParameterType::Text)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int NodeType::pointListIndex() const
{
   for (auto i = 0u; i < parameters.size(); ++i)
   {
      if (parameters[i].type == ParameterType::Points)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

std::optional<NodeType> parseNodeType(std::string_view text, NodeKind kind, std::string_view origin, std::string& error)
{
   NodeType type;
   type.kind = kind;
   type.origin = origin;

   auto has_mode = false;
   auto line_number = 0;
   std::string_view create_text;
   auto create_line = 0;
   std::size_t position = 0;

   // the header is the run of "// @" lines (blank lines allowed) at the top; the GLSL starts after it
   while (position < text.size())
   {
      const auto line_end = text.find('\n', position);
      const auto next = (line_end == std::string_view::npos) ? text.size() : (line_end + 1);
      const auto line = trim(text.substr(position, next - position));
      if (!line.empty() && !line.starts_with(header_prefix))
      {
         break;
      }
      ++line_number;
      position = next;
      if (line.empty())
      {
         continue;
      }

      const auto content = line.substr(header_prefix.size());
      const auto space = content.find_first_of(" \t");
      const auto key = content.substr(0, space);
      const auto value = (space == std::string_view::npos) ? std::string_view{} : trim(content.substr(space));

      if (key == "node")
      {
         if (!isIdentifier(value))
         {
            error = located(origin, line_number, "@node needs an id made of letters, digits and underscores");
            return std::nullopt;
         }
         type.id = value;
      }
      else if (key == "name")
      {
         type.name = value;
      }
      else if (key == "category")
      {
         type.category = value;
      }
      else if (key == "tags")
      {
         std::istringstream list{std::string(value)};
         std::string tag;
         while (std::getline(list, tag, ','))
         {
            if (const auto word = trim(tag); !word.empty())
            {
               type.tags.emplace_back(word);
            }
         }
      }
      else if (key == "replaced_by")
      {
         type.replaced_by = value;
         type.retired = true;
         type.hidden = true;
      }
      else if (key == "retired")
      {
         type.retired = true;
         type.hidden = true;
      }
      else if (key == "cutter")
      {
         type.cutter = true;
      }
      else if (key == "hidden")
      {
         type.hidden = true;
      }
      else if (key == "icon")
      {
         if (!isIdentifier(value))
         {
            error = located(origin, line_number, "@icon needs an icon name made of letters, digits and underscores");
            return std::nullopt;
         }
         type.icon = value;
      }
      else if (key == "order")
      {
         const auto* end = value.data() + value.size();
         const auto result = std::from_chars(value.data(), end, type.order);
         if ((result.ec != std::errc()) || (result.ptr != end))
         {
            error = located(origin, line_number, "@order needs a whole number");
            return std::nullopt;
         }
      }
      else if (key == "create")
      {
         // parsed after the header, so it may come before the parameters it names
         create_text = value;
         create_line = line_number;
      }
      else if (key == "mode")
      {
         const auto mode = parseMode(value);
         if (!mode)
         {
            error = located(origin, line_number, "unknown @mode '" + std::string(value) + "' (expected union, subtract or intersect)");
            return std::nullopt;
         }
         type.mode = *mode;
         has_mode = true;
      }
      else if (key == "space")
      {
         if ((value != "parent") && (value != "local"))
         {
            error = located(origin, line_number, "unknown @space '" + std::string(value) + "' (expected parent or local)");
            return std::nullopt;
         }
         type.parent_space = (value == "parent");
      }
      else if (key == "dress")
      {
         if (!parseDefaultLook(value, type.dress))
         {
            error = located(origin, line_number, "@dress needs a material id, then <parameter>=<number or r,g,b> if wanted");
            return std::nullopt;
         }
      }
      else if (key == "relief")
      {
         if (!parseDefaultRelief(value, type.relief))
         {
            error = located(origin, line_number, "@relief needs strength=<mm> and detail=<mm>");
            return std::nullopt;
         }
      }
      else if (key == "bump")
      {
         if (!parseDefaultBump(value, type.bump))
         {
            error = located(origin, line_number, "@bump needs a pattern id, then strength=<mm> and shade=<0..1> if wanted");
            return std::nullopt;
         }
      }
      else if (key == "blend")
      {
         if (!isIdentifier(value))
         {
            error = located(origin, line_number, "@blend needs a style id such as sharp, smooth or chamfer");
            return std::nullopt;
         }
         type.blend = value;
      }
      else if (key == "param")
      {
         ParameterSpec spec;
         std::string parameter_error;
         if (!parseParameter(value, spec, parameter_error))
         {
            error = located(origin, line_number, parameter_error);
            return std::nullopt;
         }
         if (type.parameterIndex(spec.name) >= 0)
         {
            error = located(origin, line_number, "parameter '" + spec.name + "' is declared twice");
            return std::nullopt;
         }
         if ((spec.type == ParameterType::Points) && (type.pointListIndex() >= 0))
         {
            error = located(origin, line_number, "a node has at most one points parameter");
            return std::nullopt;
         }
         if ((spec.type == ParameterType::Text) && (type.textIndex() >= 0))
         {
            error = located(origin, line_number, "a node has at most one text parameter");
            return std::nullopt;
         }
         if ((spec.type == ParameterType::Balls) && (type.ballListIndex() >= 0))
         {
            error = located(origin, line_number, "a node has at most one balls parameter");
            return std::nullopt;
         }
         type.parameters.push_back(spec);
      }
      else
      {
         error = located(origin, line_number, "unknown header key '@" + std::string(key) + "'");
         return std::nullopt;
      }
   }
   type.code = text.substr(position);
   if (create_line > 0)
   {
      std::string create_error;
      if (!parseCreationSteps(create_text, type.parameters, type.creation, create_error))
      {
         error = located(origin, create_line, create_error);
         return std::nullopt;
      }
   }

   if (type.id.empty())
   {
      error = unlocated(origin, "missing '// @node <id>' header line");
      return std::nullopt;
   }
   if (type.name.empty())
   {
      type.name = type.id;
   }

   type.has_sdf = definesFunction(type.code, "float", "sdf");
   type.has_coordinates = definesFunction(type.code, "SurfaceCoordinates", "coordinates");
   type.reads_coordinates = std::regex_search(type.code, std::regex(R"(\.coordinates\b)"));
   type.uses_wear_helpers = std::regex_search(type.code, std::regex(R"(\bwear[A-Z]\w*\()"));
   type.reads_shape_normal = type.code.contains("wearShapeNormal(");
   type.has_lamp = definesFunction(type.code, "vec3", "lamp") && definesFunction(type.code, "float", "lampArea");
   type.has_warp = definesFunction(type.code, "vec3", "warp");
   type.has_copies = definesFunction(type.code, "int", "copyCount") && definesFunction(type.code, "CopyPlace", "copyPlace") &&
                     definesFunction(type.code, "float", "copiesBeyond");
   type.carves = definesFunction(type.code, "float", "carve");
   type.limits_cuts = definesFunction(type.code, "float", "cutShare");
   type.has_adjust = type.carves || type.limits_cuts || definesFunction(type.code, "float", "adjust");
   type.has_combine = definesFunction(type.code, "float", "combine");
   type.has_weight = definesFunction(type.code, "float", "weight");
   type.has_surround = definesFunction(type.code, "bool", "surround");
   type.has_sdf2d = definesFunction(type.code, "float", "sdf2d");
   type.has_warp2d = definesFunction(type.code, "vec2", "warp2d");
   type.has_adjust2d = definesFunction(type.code, "float", "adjust2d");
   type.has_lift = definesFunction(type.code, "float", "lift");
   type.has_material = definesFunction(type.code, "Look", "material");
   type.has_mask = definesFunction(type.code, "float", "mask");
   type.has_pattern = definesFunction(type.code, "float", "pattern");
   type.reads_pattern = definesFunction(type.code, "bool", "near") && type.has_adjust;
   type.moves_one_side =
      type.reads_pattern && definesFunction(type.code, "vec3", "reliefShift") && definesFunction(type.code, "float", "reliefJoin");

   switch (kind)
   {
      case NodeKind::Primitive:
         if (!type.has_sdf)
         {
            error = unlocated(origin, "a primitive must define 'float sdf(vec3 p)'");
            return std::nullopt;
         }
         break;
      case NodeKind::Modifier:
         if (type.parent_space && (!type.has_warp || type.has_warp2d || type.has_adjust2d || type.has_lift))
         {
            error = unlocated(origin, "@space parent needs a 3D modifier: 'vec3 warp(vec3 p)', no 2D entries and no lift");
            return std::nullopt;
         }
         if (!type.has_warp && !type.has_copies && !type.has_adjust && !type.has_warp2d && !type.has_adjust2d && !type.has_lift &&
             !type.has_coordinates)
         {
            error = unlocated(
               origin,
               "a modifier must define 'vec3 warp(vec3 p)', 'float adjust(float d, vec3 p)', 'vec2 warp2d(vec2 p)', "
               "'float adjust2d(float d, vec2 p)', 'float lift(vec3 p)' or "
               "'SurfaceCoordinates coordinates(vec3 p, SurfaceCoordinates shape)'"
            );
            return std::nullopt;
         }
         break;
      case NodeKind::Material:
         if (!type.has_material)
         {
            error = unlocated(origin, "a material must define 'Look material(SurfaceInfo info)'");
            return std::nullopt;
         }
         break;
      case NodeKind::Mask:
         if (!type.has_mask)
         {
            error = unlocated(origin, "a mask must define 'float mask(SurfaceInfo info)'");
            return std::nullopt;
         }
         break;
      case NodeKind::Pattern:
         if (!type.has_pattern)
         {
            error = unlocated(origin, "a pattern must define 'float pattern(SurfaceInfo info)'");
            return std::nullopt;
         }
         break;
      case NodeKind::Profile:
         if (!type.has_sdf2d)
         {
            error = unlocated(origin, "a profile must define 'float sdf2d(vec2 p)'");
            return std::nullopt;
         }
         break;
      case NodeKind::Operation:
         if (!type.has_combine)
         {
            error = unlocated(origin, "an operation must define 'float combine(float a, float b)'");
            return std::nullopt;
         }
         if (!has_mode)
         {
            error = unlocated(origin, "an operation needs a '// @mode union|subtract|intersect' line");
            return std::nullopt;
         }
         if (type.blend.empty())
         {
            type.blend = default_blend;
         }
         break;
   }
   return type;
}
