#ifndef TEXTOUTLINE_H
#define TEXTOUTLINE_H

#include <string>
#include <vector>

#include "core/outlinecurve.h"

/// \brief the outlines of the letters of a text in the embedded font (Inter Bold, SIL OFL 1.1), as the line and arc
/// pieces the Outline profile measures. The pieces of all letters are one list: inside is decided by counting
/// crossings, so the holes of letters such as A, o and 8 need nothing special.
namespace textoutline
{
/// \brief how the lines of a text sit around the origin.
enum class Alignment
{
   Left,    //!< lines start at x = 0
   Centre,  //!< lines are centred on x = 0
   Right,   //!< lines end at x = 0
};

/// \brief returns the pieces of the text (UTF-8, \n starts a new line) with capital letters 1 high: the first line's
/// capitals run from y = -0.5 to 0.5, later lines go down. spacing is added between letters, in capital heights.
std::vector<outlinecurve::Piece> pieces(const std::string& text, float spacing, Alignment alignment);
}  // namespace textoutline

#endif  // TEXTOUTLINE_H
