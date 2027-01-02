#include "core/partsearch.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

namespace
{
std::string lowered(std::string_view text)
{
   std::string result(text);
   std::ranges::transform(result, result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return result;
}

/// \brief splits at everything that is neither a letter, a digit nor a dot (M2.5 stays one word).
std::vector<std::string> words(std::string_view text)
{
   std::vector<std::string> result(1);
   for (const char c : lowered(text))
   {
      if ((std::isalnum(static_cast<unsigned char>(c)) != 0) || (c == '.'))
      {
         result.back() += c;
      }
      else if (!result.back().empty())
      {
         result.emplace_back();
      }
   }
   if (result.back().empty())
   {
      result.pop_back();
   }
   return result;
}

bool startsAnyWord(std::string_view text, const std::string& start)
{
   return std::ranges::any_of(words(text), [&](const std::string& word) { return word.starts_with(start); });
}

/// \brief returns how well one word fits a part, or nothing when it does not. A choice it names goes into the preset.
std::optional<int> scoreOf(const NodeType& part, const std::string& word, std::map<std::string, float>& preset)
{
   constexpr int by_name = 8;
   constexpr int by_tag = 4;
   constexpr int by_group = 2;
   constexpr int by_choice = 1;
   for (const auto& parameter : part.parameters)
   {
      const auto choice = std::ranges::find_if(parameter.choices, [&](const std::string& name) { return lowered(name) == word; });
      if (choice != parameter.choices.end())
      {
         preset[parameter.name] = static_cast<float>(choice - parameter.choices.begin());
         return by_choice;
      }
   }
   if (startsAnyWord(part.name, word))
   {
      return by_name;
   }
   if (std::ranges::any_of(part.tags, [&](const std::string& tag) { return startsAnyWord(tag, word); }))
   {
      return by_tag;
   }
   if (startsAnyWord(part.category, word))
   {
      return by_group;
   }
   return std::nullopt;
}

std::vector<const NodeType*> allParts(const NodeLibrary& library)
{
   auto parts = library.ofKind(NodeKind::Primitive);
   const auto patterns = library.ofKind(NodeKind::Pattern);
   parts.insert(parts.end(), patterns.begin(), patterns.end());
   std::erase_if(parts, [](const NodeType* type) { return type->tags.empty() || type->hidden; });
   return parts;
}
}  // namespace

std::vector<std::string> partsearch::groups(const NodeLibrary& library)
{
   std::vector<std::string> result;
   for (const auto* part : allParts(library))
   {
      if (std::ranges::find(result, part->category) == result.end())
      {
         result.push_back(part->category);
      }
   }
   return result;
}

std::vector<partsearch::Match>
partsearch::find(const NodeLibrary& library, std::string_view search, std::string_view group, std::vector<const NodeType*> own)
{
   const auto shipped = allParts(library);
   own.insert(own.end(), shipped.begin(), shipped.end());
   const auto wanted = words(search);
   std::vector<std::pair<int, Match>> found;
   for (const auto* part : own)
   {
      if (!group.empty() && (lowered(part->category) != lowered(group)))
      {
         continue;
      }
      Match match{part, {}};
      int total = 0;
      const bool fits = std::ranges::all_of(
         wanted,
         [&](const std::string& word)
         {
            const auto score = scoreOf(*part, word, match.preset);
            total += score.value_or(0);
            return score.has_value();
         }
      );
      if (fits)
      {
         found.emplace_back(total, std::move(match));
      }
   }
   std::ranges::stable_sort(found, std::ranges::greater{}, &std::pair<int, Match>::first);
   std::vector<Match> result;
   for (auto& [score, match] : found)
   {
      result.push_back(std::move(match));
   }
   return result;
}
