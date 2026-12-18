#ifndef UNITS_H
#define UNITS_H

#include <string>

/// \brief the unit lengths are shown in. The scene always stores millimetres.
enum class DisplayUnit
{
   Millimetre,
   Centimetre,
   Metre,
   Inch,
};

/// \brief returns the unit's short name ("mm", "cm", "m", "in").
const char* unitSuffix(DisplayUnit unit);

/// \brief returns how many millimetres one display unit is.
double millimetresPerUnit(DisplayUnit unit);

/// \brief converts millimetres to the display unit.
double toDisplay(double millimetres, DisplayUnit unit);

/// \brief converts a value in the display unit to millimetres.
double fromDisplay(double value, DisplayUnit unit);

/// \brief formats a length for labels, e.g. "12.5 mm".
std::string formatLength(double millimetres, DisplayUnit unit);

#endif  // UNITS_H
