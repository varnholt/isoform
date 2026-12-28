#include "core/uniquenames.h"

#include <algorithm>
#include <utility>

std::string UniqueNames::take(std::string name)
{
   std::ranges::replace_if(name, [](char c) { return (c == '\r') || (c == '\n'); }, ' ');
   if (name.empty())
   {
      name = "object";
   }
   std::string unique = name;
   for (int number = 2; !_taken.insert(unique).second; ++number)
   {
      unique = name + " " + std::to_string(number);
   }
   return unique;
}
