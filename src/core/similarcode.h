#ifndef SIMILARCODE_H
#define SIMILARCODE_H

#include <optional>
#include <string>
#include <vector>

/// \brief finds pieces of shader code that differ only in their numbers, so one piece in a loop can stand for all of
/// them. A graphics driver then builds that code once.
namespace similarcode
{
/// \brief returns the code with a mark in place of every number. Pieces with the same shape can share their code.
std::string shapeOf(const std::string& code);

struct SharedCode
{
   std::string code;               //!< reads the numbers that differ as row0.x, row0.y, ... row1.x, ...
   int entries = 0;                //!< how many vec4 one piece's numbers take
   std::vector<std::string> rows;  //!< entries vec4 per piece, piece after piece
};

/// \brief returns the shared code of pieces with the same shapeOf(), or nothing when a number that differs has to stay
/// a constant.
std::optional<SharedCode> share(const std::vector<std::string>& pieces);

/// \brief declares row0, row1, ... for those that code reads, from the table at the index named at.
std::string readRows(const std::string& code, const SharedCode& shared, const std::string& table, const std::string& at);
}  // namespace similarcode

#endif  // SIMILARCODE_H
