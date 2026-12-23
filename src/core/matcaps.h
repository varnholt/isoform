#ifndef MATCAPS_H
#define MATCAPS_H

#include <string>
#include <string_view>
#include <vector>

/// \brief one of the built-in MatCap images: a picture of a lit ball the MatCap display looks surface colours up
/// in, by where each surface normal points. The images are drawn by tools/make_matcaps.py.
struct Matcap
{
   std::string_view name;   //!< as on the command line and in settings, e.g. "clay_red"
   std::string_view label;  //!< as shown to the user
};

/// \brief returns the built-in MatCaps, the default first.
const std::vector<Matcap>& matcaps();

/// \brief returns whether a name is one of the built-in MatCaps.
bool isMatcap(std::string_view name);

/// \brief returns the PNG bytes of a built-in MatCap, empty for an unknown name.
std::string matcapImage(std::string_view name);

#endif  // MATCAPS_H
