#include "core/nodefile.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <locale>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

namespace
{
constexpr std::string_view embedded_root = "library/";
constexpr std::string_view reserved_prefix = "gl_";
constexpr std::string_view fallback_id = "my_node";

/// the functions a node file defines for the program to call; the generator gives them their own names per node
constexpr std::array<std::string_view, 17> entry_functions{
   "sdf",
   "lamp",
   "lampArea",
   "coordinates",
   "warp",
   "adjust",
   "warp2d",
   "adjust2d",
   "near",
   "reliefShift",
   "reliefJoin",
   "lift",
   "combine",
   "weight",
   "sdf2d",
   "material",
   "mask"
};
constexpr std::string_view pattern_entry = "pattern";

/// the shortest text that reads back as the same number, with '.' whatever the user's locale
std::string numberText(float value)
{
   constexpr auto shortest = 6;
   constexpr auto exact = 9;
   std::string text;
   for (auto digits = shortest; digits <= exact; ++digits)
   {
      std::ostringstream stream;
      stream.imbue(std::locale::classic());
      stream.precision(digits);
      stream << value;
      text = stream.str();
      std::istringstream reader(text);
      reader.imbue(std::locale::classic());
      auto read = 0.0f;
      if ((reader >> read) && (read == value))
      {
         break;
      }
   }
   return text;
}

const char* typeText(ParameterType type)
{
   switch (type)
   {
      case ParameterType::Float:
         return "float";
      case ParameterType::Vec2:
         return "vec2";
      case ParameterType::Vec3:
         return "vec3";
      case ParameterType::Bool:
         return "bool";
      case ParameterType::Points:
         return "points";
      case ParameterType::Balls:
         return "balls";
      case ParameterType::Text:
         return "text";
   }
   return "float";
}

const char* unitText(ParameterUnit unit)
{
   switch (unit)
   {
      case ParameterUnit::Length:
         return "length";
      case ParameterUnit::Angle:
         return "angle";
      case ParameterUnit::Scalar:
         return "scalar";
      case ParameterUnit::Count:
         return "count";
      case ParameterUnit::Color:
         return "color";
   }
   return "scalar";
}

std::string defaultsText(const ParameterSpec& spec)
{
   std::string text;
   const auto add = [&text](float value) { text += " " + numberText(value); };
   switch (spec.type)
   {
      case ParameterType::Points:
         for (const auto& point : spec.default_points)
         {
            add(point.x);
            add(point.y);
            add(point.z);
         }
         break;
      case ParameterType::Balls:
         for (const auto& ball : spec.default_balls)
         {
            add(ball.position.x);
            add(ball.position.y);
            add(ball.position.z);
            add(ball.radius);
            add(static_cast<float>(ball.parent));
         }
         break;
      case ParameterType::Text:
         text = " \"" + spec.default_text + "\"";
         break;
      case ParameterType::Float:
      case ParameterType::Vec2:
      case ParameterType::Vec3:
      case ParameterType::Bool:
         for (auto i = 0; i < componentCount(spec.type); ++i)
         {
            add(spec.default_value[i]);
         }
         break;
   }
   return text;
}

std::string parameterText(const ParameterSpec& spec)
{
   std::string text = spec.name + " " + typeText(spec.type) + " " + unitText(spec.unit) + defaultsText(spec);
   if (spec.choices.empty())
   {
      if (std::isfinite(spec.min_value))
      {
         text += " min=" + numberText(spec.min_value);
      }
      if (std::isfinite(spec.max_value))
      {
         text += " max=" + numberText(spec.max_value);
      }
   }
   else
   {
      // the choices set the range
      std::string names;
      for (const auto& choice : spec.choices)
      {
         names += (names.empty() ? "" : "|") + choice;
      }
      text += " choices=\"" + names + "\"";
   }
   if (spec.step > 0.0f)
   {
      text += " step=" + numberText(spec.step);
   }
   if (!spec.zero_name.empty())
   {
      text += " zero=\"" + spec.zero_name + "\"";
   }
   return text + " label=\"" + spec.label + "\"";
}

std::string targetsText(const std::vector<ParameterTarget>& targets, const std::vector<ParameterSpec>& parameters)
{
   constexpr std::array components{".x", ".y", ".z"};
   std::string text;
   for (const auto& target : targets)
   {
      const auto& spec = parameters.at(static_cast<std::size_t>(target.parameter));
      text += (text.empty() ? "" : "/") + spec.name;
      if (componentCount(spec.type) > 1)
      {
         text += components.at(static_cast<std::size_t>(target.component));
      }
   }
   return text;
}

std::string creationText(const NodeType& type)
{
   std::string text;
   for (const auto& step : type.creation)
   {
      std::string keyword = creationStepName(step.kind);
      std::ranges::transform(keyword, keyword.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      text += (text.empty() ? "" : " ") + keyword + "(" + targetsText(step.targets, type.parameters);
      if (step.kind == CreationStepKind::Base)
      {
         text += ", " + targetsText(step.second_targets, type.parameters);
      }
      text += ")";
   }
   return text;
}

const char* modeText(BooleanMode mode)
{
   switch (mode)
   {
      case BooleanMode::Union:
         return "union";
      case BooleanMode::Subtract:
         return "subtract";
      case BooleanMode::Intersect:
         return "intersect";
   }
   return "union";
}

bool isWordCharacter(char c)
{
   return (std::isalnum(static_cast<unsigned char>(c)) != 0) || (c == '_');
}

/// \brief replaces whole words; members after a '.' keep their names.
std::string renameWords(const std::string& code, const std::set<std::string>& names, const std::string& prefix)
{
   std::string result;
   for (std::size_t at = 0; at < code.size();)
   {
      if (!isWordCharacter(code[at]))
      {
         result += code[at++];
         continue;
      }
      auto end = at;
      while ((end < code.size()) && isWordCharacter(code[end]))
      {
         ++end;
      }
      const auto word = code.substr(at, end - at);
      const bool member = (at > 0) && (code[at - 1] == '.');
      result += ((!member && names.contains(word)) ? prefix : std::string()) + word;
      at = end;
   }
   return result;
}
}  // namespace

std::set<std::string> nodefile::definedNames(const std::string& code)
{
   std::set<std::string> names;
   auto depth = 0;           // of braces and parentheses
   auto after_word = false;  // the token before this one was a word, such as a type
   for (std::size_t at = 0; at < code.size();)
   {
      const auto rest = std::string_view(code).substr(at);
      if (rest.starts_with("//"))
      {
         at = std::min(code.find('\n', at), code.size());
      }
      else if (rest.starts_with("/*"))
      {
         const auto end = code.find("*/", at + 2);
         at = (end == std::string::npos) ? code.size() : (end + 2);
      }
      else if (rest.front() == '#')
      {
         auto end = std::min(code.find('\n', at), code.size());
         static const std::regex define(R"(^#\s*define\s+(\w+))");
         std::smatch match;
         const auto line = code.substr(at, end - at);
         if (std::regex_search(line, match, define))
         {
            names.insert(match[1].str());
         }
         while ((end < code.size()) && (code.find_last_not_of(" \t\r", end - 1) != std::string::npos) &&
                (code[code.find_last_not_of(" \t\r", end - 1)] == '\\'))
         {
            end = std::min(code.find('\n', end + 1), code.size());  // a macro that goes on in the next line
         }
         at = end;
         after_word = false;
      }
      else if (isWordCharacter(rest.front()))
      {
         auto end = at;
         while ((end < code.size()) && isWordCharacter(code[end]))
         {
            ++end;
         }
         const auto next = code.find_first_not_of(" \t\r\n", end);
         const auto follows = (next == std::string::npos) ? '\0' : code[next];
         if ((depth == 0) && after_word && (std::string_view("(=[;{").find(follows) != std::string_view::npos))
         {
            names.insert(code.substr(at, end - at));
         }
         after_word = true;
         at = end;
      }
      else
      {
         const auto c = rest.front();
         if ((c == '{') || (c == '('))
         {
            ++depth;
         }
         else if ((c == '}') || (c == ')'))
         {
            --depth;
         }
         after_word = after_word && (std::isspace(static_cast<unsigned char>(c)) != 0);
         ++at;
      }
   }
   return names;
}

std::string nodefile::write(const NodeType& type)
{
   std::string text;
   const auto line = [&text](const std::string& key, const std::string& value)
   { text += "// @" + key + (value.empty() ? "" : " ") + value + "\n"; };
   line("node", type.id);
   line("name", type.name);
   if (!type.category.empty())
   {
      line("category", type.category);
   }
   if (type.order != NodeType().order)
   {
      line("order", std::to_string(type.order));
   }
   if (!type.tags.empty())
   {
      std::string tags;
      for (const auto& tag : type.tags)
      {
         tags += (tags.empty() ? "" : ", ") + tag;
      }
      line("tags", tags);
   }
   if (type.cutter)
   {
      line("cutter", "");
   }
   if (!type.replaced_by.empty())
   {
      line("replaced_by", type.replaced_by);
   }
   else if (type.retired)
   {
      line("retired", "");
   }
   else if (type.hidden)
   {
      line("hidden", "");
   }
   if (!type.icon.empty())
   {
      line("icon", type.icon);
   }
   if (type.kind == NodeKind::Operation)
   {
      line("mode", modeText(type.mode));
      line("blend", type.blend);
   }
   if (type.parent_space)
   {
      line("space", "parent");
   }
   if (!type.bump.pattern.empty())
   {
      line("bump", type.bump.pattern + " strength=" + numberText(type.bump.strength) + " shade=" + numberText(type.bump.shade));
   }
   if ((type.relief.strength != DefaultRelief().strength) || (type.relief.detail != DefaultRelief().detail))
   {
      line("relief", "strength=" + numberText(type.relief.strength) + " detail=" + numberText(type.relief.detail));
   }
   for (const auto& parameter : type.parameters)
   {
      line("param", parameterText(parameter));
   }
   if (!type.creation.empty())
   {
      line("create", creationText(type));
   }
   return text + type.code;
}

std::string nodefile::freeId(std::string_view name, const NodeLibrary& library)
{
   std::string id;
   for (const auto c : name)
   {
      const auto byte = static_cast<unsigned char>(c);
      if ((byte < 0x80) && (std::isalnum(byte) != 0))
      {
         id += static_cast<char>(std::tolower(byte));
      }
      else if (!id.empty() && (id.back() != '_'))
      {
         id += '_';  // GLSL keeps names with two underscores in a row for itself
      }
   }
   while (!id.empty() && (id.back() == '_'))
   {
      id.pop_back();
   }
   if (id.empty())
   {
      id = fallback_id;
   }
   if (id.starts_with(reserved_prefix) || (std::isdigit(static_cast<unsigned char>(id.front())) != 0))
   {
      id = "my_" + id;
   }
   const auto base = id;
   for (auto number = 2; library.find(id) != nullptr; ++number)
   {
      id = base + "_" + std::to_string(number);
   }
   return id;
}

NodeType nodefile::copyOf(const NodeType& type, const std::string& id)
{
   auto copy = type;
   auto names = definedNames(copy.code);
   for (const auto entry : entry_functions)
   {
      names.erase(std::string(entry));
   }
   names.erase(std::string(pattern_entry));
   for (const auto& parameter : copy.parameters)
   {
      names.erase(parameter.name);
   }
   copy.code = renameWords(copy.code, names, id + "_");
   copy.id = id;
   copy.origin.clear();
   copy.order = NodeType().order;
   copy.replaced_by.clear();
   copy.retired = false;
   copy.hidden = false;
   return copy;
}

std::string nodefile::problem(const NodeType& type)
{
   if (type.name.find_first_not_of(" \t") == std::string::npos)
   {
      return "Give it a name.";
   }
   for (const auto& spec : type.parameters)
   {
      const auto label = spec.label.empty() ? spec.name : spec.label;
      if (spec.label.find('"') != std::string::npos)
      {
         return "The label of " + spec.name + " cannot contain a double quote.";
      }
      if (spec.min_value > spec.max_value)
      {
         return label + ": the minimum is larger than the maximum.";
      }
      if (!isListType(spec.type) && (clampToSpec(spec, spec.default_value) != spec.default_value))
      {
         return label + ": the default is outside the minimum and maximum.";
      }
   }
   // whatever the file format cannot hold would come back changed, so read the file as the program will
   std::string error;
   const auto read = reread(type, error);
   if (!read)
   {
      return error;
   }
   return (write(*read) == write(type)) ? std::string() : std::string("A name or label holds something a node file cannot store.");
}

std::optional<NodeType> nodefile::reread(const NodeType& type, std::string& error)
{
   constexpr std::string_view place = "node";
   auto read = parseNodeType(write(type), type.kind, place, error);
   if (!read)
   {
      // "node:12: ..." or "node: ...": the header line means nothing to someone who sees the form
      auto start = place.size();
      while ((start < error.size()) && ((error[start] == ':') || (std::isdigit(static_cast<unsigned char>(error[start])) != 0)))
      {
         ++start;
      }
      error = error.substr(std::min(error.find_first_not_of(' ', start), error.size()));
      if (!error.empty())
      {
         error.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(error.front())));
      }
      return std::nullopt;
   }
   read->origin = type.origin;
   return read;
}

bool nodefile::isUserNode(const NodeType& type)
{
   return !type.origin.empty() && !type.origin.starts_with(embedded_root);
}

bool nodefile::save(NodeType& type, const std::filesystem::path& nodes_folder, std::string& error)
{
   error = problem(type);
   if (!error.empty())
   {
      return false;
   }
   type = *reread(type, error);
   const bool update = isUserNode(type);
   const auto path = update ? std::filesystem::path(type.origin) : (nodes_folder / NodeLibrary::folderOf(type.kind) / (type.id + ".glsl"));
   std::error_code status;
   if (!update && std::filesystem::exists(path, status))
   {
      error = "There is already a file " + path.generic_string() + ". Choose another name.";
      return false;
   }
   std::filesystem::create_directories(path.parent_path(), status);
   // written beside the target first, so a full disk never leaves half a node
   auto partial = path;
   partial += ".part";
   {
      std::ofstream file(partial, std::ios::binary);
      file << write(type);
      file.close();
      if (!file)
      {
         std::filesystem::remove(partial, status);
         error = "Cannot write " + path.generic_string();
         return false;
      }
   }
   std::filesystem::rename(partial, path, status);
   if (status)
   {
      error = "Cannot write " + path.generic_string() + ": " + status.message();
      std::filesystem::remove(partial, status);
      return false;
   }
   type.origin = path.generic_string();
   return true;
}
