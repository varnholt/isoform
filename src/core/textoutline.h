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

/// \brief how the words round a circle are turned.
enum class Facing
{
   Upright,   //!< all of them stand upright
   Outwards,  //!< heads away from the centre
   Readable,  //!< like Outwards, but those of the lower half are turned over
};

/// \brief where words go round a circle: clockwise from the first one, 0 degrees is up.
struct Circle
{
   float radius = 1.0f;  //!< of the middle of the words, in capital heights
   float start_degrees = 0.0f;
   float sweep_degrees = 360.0f;  //!< below 360 the last word stands at its end
   Facing facing = Facing::Upright;
};

/// \brief returns the pieces of the words of a text (split at spaces), spread evenly round a circle about the origin.
std::vector<outlinecurve::Piece> piecesRound(const std::string& text, float spacing, const Circle& circle);
}  // namespace textoutline

#endif  // TEXTOUTLINE_H
