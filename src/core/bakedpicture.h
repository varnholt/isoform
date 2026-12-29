#ifndef BAKEDPICTURE_H
#define BAKEDPICTURE_H

#include <string>
#include <vector>

/// \brief pictures written into shader code, for places that cannot load an image file, such as Shadertoy.
namespace bakedpicture
{
struct Code
{
   std::string text;                   //!< GLSL: vec2 pictureSize(int) and vec4 pictureTexel(int, vec2 uv), linear colours
   std::vector<std::string> left_out;  //!< the pictures that could not be read, and why, for the user
   std::vector<std::string> notes;     //!< what was made smaller
};

/// \brief writes image files (PNG, JPEG, BMP) as constant arrays, small enough for browsers. A picture in one colour, such
/// as a logo or a word, only keeps its shape and so stays the sharpest.
/// \param names what the notes call the pictures, one for each
Code write(const std::vector<std::string>& files, const std::vector<std::string>& names);
}  // namespace bakedpicture

#endif  // BAKEDPICTURE_H
