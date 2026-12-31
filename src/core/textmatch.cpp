#include "core/textmatch.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace
{
std::vector<std::string> words(std::string_view text)
{
   std::vector<std::string> result(1);
   for (const char c : text)
   {
      if (std::isalnum(static_cast<unsigned char>(c)) != 0)
      {
         result.back() += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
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

bool startsOne(const std::vector<std::string>& candidates, const std::string& start)
{
   return std::ranges::any_of(candidates, [&](const std::string& word) { return word.starts_with(start); });
}
}  // namespace

std::optional<int> textmatch::score(std::string_view search, std::string_view name, std::string_view other_words)
{
   constexpr int whole_name = 8;
   constexpr int start_of_name = 4;
   constexpr int in_name = 2;
   const std::vector<std::string> typed = words(search);
   const std::vector<std::string> name_words = words(name);
   const std::vector<std::string> others = words(other_words);
   int total = 0;
   for (const std::string& word : typed)
   {
      if (startsOne(name_words, word))
      {
         total += in_name;
      }
      else if (!startsOne(others, word))
      {
         return std::nullopt;
      }
   }
   if (!typed.empty() && !name_words.empty() && name_words.front().starts_with(typed.front()))
   {
      total += start_of_name;
   }
   total += (!typed.empty() && (typed == name_words)) ? whole_name : 0;
   return total;
}
