#ifndef TEXTMATCH_H
#define TEXTMATCH_H

#include <optional>
#include <string_view>

/// \brief how well a typed search fits a named thing, for the editor's Find box.
namespace textmatch
{
/// \brief returns a score, higher for a better fit, or nothing when a word of the search fits neither text.
///
/// Each word of the search must start a word of the name or of the other words. Fits in the name count more than fits
/// elsewhere, and a name that begins with the search comes first. Upper and lower case are the same; an empty search
/// fits everything alike.
std::optional<int> score(std::string_view search, std::string_view name, std::string_view other_words);
}  // namespace textmatch

#endif  // TEXTMATCH_H
