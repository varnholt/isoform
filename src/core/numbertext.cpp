#include "core/numbertext.h"

#include <cctype>
#include <charconv>
#include <locale>
#include <sstream>
#include <string>
#include <version>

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
