#ifndef UNIQUENAMES_H
#define UNIQUENAMES_H

#include <set>
#include <string>

/// \brief hands out object names for an export file: the scene's own names, with a number added to repeated ones
/// ("M4 screw", "M4 screw 2"), because many programs need every name in a file to be different.
class UniqueNames
{
public:
   /// \brief returns the name to write for the next object; line breaks become spaces and an empty name "object".
   std::string take(std::string name);

private:
   std::set<std::string> _taken;
};

#endif  // UNIQUENAMES_H
