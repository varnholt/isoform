#pragma once
#include <string_view>

/// \brief reads a number that makes up the whole text, with '.' as the decimal point whatever the user's locale; false
/// when the text is anything else, and `value` is then undefined.
bool parseFloat(std::string_view text, float& value);
