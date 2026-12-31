#include "core/similarcode.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace similarcode
{
namespace
{
constexpr auto mark = '\x01';
constexpr std::size_t numbers_per_entry = 4;

struct Split
{
   std::string shape;
   std::vector<std::string> numbers;
};

bool belongsToName(char c)
{
   return (std::isalnum(static_cast<unsigned char>(c)) != 0) || (c == '_') || (c == '.');
}

/// \brief true when a minus at the end of text is a sign and not a subtraction.
bool endsWithSign(const std::string& text)
{
   if (text.empty() || (text.back() != '-'))
   {
      return false;
   }
   const auto before = text.find_last_not_of(" -");
   return (before == std::string::npos) || (std::string("(,=").find(text[before]) != std::string::npos);
}

std::size_t numberEnd(const std::string& code, std::size_t start)
{
   auto end = start;
   while ((end < code.size()) && ((std::isdigit(static_cast<unsigned char>(code[end])) != 0) || (code[end] == '.')))
   {
      ++end;
   }
   if ((end < code.size()) && (code[end] == 'e'))
   {
      ++end;
      end += ((end < code.size()) && ((code[end] == '-') || (code[end] == '+'))) ? 1 : 0;
      while ((end < code.size()) && (std::isdigit(static_cast<unsigned char>(code[end])) != 0))
      {
         ++end;
      }
   }
   return end;
}

/// \brief takes the numbers out of the code. A look's place holder (@K:name@) becomes a whole number later.
Split split(const std::string& code)
{
   Split result;
   for (std::size_t i = 0; i < code.size();)
   {
      const auto starts_name = (i == 0) || !belongsToName(code[i - 1]);
      const auto is_look = code.compare(i, 3, "@K:") == 0;
      if (!is_look && (!starts_name || (std::isdigit(static_cast<unsigned char>(code[i])) == 0)))
      {
         result.shape += code[i];
         ++i;
         continue;
      }
      const auto end = is_look ? (code.find('@', i + 1) + 1) : numberEnd(code, i);
      auto number = code.substr(i, end - i);
      if (endsWithSign(result.shape))
      {
         result.shape.pop_back();
         number.insert(0, "-");
      }
      result.shape += mark;
      result.numbers.push_back(number);
      i = end;
   }
   return result;
}

bool isWhole(const std::string& number)
{
   return number.starts_with('@') || (number.find_first_of(".e") == std::string::npos);
}
}  // namespace

std::string shapeOf(const std::string& code)
{
   return split(code).shape;
}

std::optional<SharedCode> share(const std::vector<std::string>& pieces)
{
   std::vector<Split> splits;
   std::ranges::transform(pieces, std::back_inserter(splits), split);
   const auto& first = splits.front();
   std::vector<std::vector<std::string>> columns;  // the numbers that differ, without columns that say the same
   SharedCode shared;
   std::size_t number = 0;
   for (const auto c : first.shape)
   {
      if (c != mark)
      {
         shared.code += c;
         continue;
      }
      std::vector<std::string> column;
      std::ranges::transform(splits, std::back_inserter(column), [&](const Split& piece) { return piece.numbers[number]; });
      const auto whole = isWhole(column.front());
      ++number;
      if (std::ranges::all_of(column, [&](const std::string& value) { return value == column.front(); }))
      {
         shared.code += column.front();
         continue;
      }
      const auto mixed = std::ranges::any_of(column, [&](const std::string& value) { return isWhole(value) != whole; });
      if (mixed || shared.code.ends_with('['))
      {
         return std::nullopt;
      }
      if (whole)
      {
         std::ranges::for_each(column, [](std::string& value) { value += ".0"; });
      }
      const auto known = std::ranges::find(columns, column);
      const auto place = static_cast<std::size_t>(known - columns.begin());
      if (known == columns.end())
      {
         columns.push_back(column);
      }
      const auto read = "row" + std::to_string(place / numbers_per_entry) + "." + "xyzw"[place % numbers_per_entry];
      shared.code += whole ? ("int(" + read + ")") : read;
   }
   shared.entries = static_cast<int>((columns.size() + numbers_per_entry - 1) / numbers_per_entry);
   for (std::size_t piece = 0; piece < pieces.size(); ++piece)
   {
      for (std::size_t entry = 0; entry < static_cast<std::size_t>(shared.entries); ++entry)
      {
         std::string row = "vec4(";
         for (std::size_t i = 0; i < numbers_per_entry; ++i)
         {
            const auto column = entry * numbers_per_entry + i;
            row += (i > 0) ? ", " : "";
            row += (column < columns.size()) ? columns[column][piece] : std::string("0.0");
         }
         shared.rows.push_back(row + ")");
      }
   }
   return shared;
}

std::string readRows(const std::string& code, const SharedCode& shared, const std::string& table, const std::string& at)
{
   std::string text;
   for (int entry = 0; entry < shared.entries; ++entry)
   {
      const auto name = "row" + std::to_string(entry);
      if (code.find(name + ".") != std::string::npos)
      {
         text += "   vec4 " + name + " = " + table + "[" + at + " + " + std::to_string(entry) + "];\n";
      }
   }
   return text;
}
}  // namespace similarcode
