#ifndef ICONPICTURE_H
#define ICONPICTURE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <string>
#include <string_view>
#include <vector>

/// \brief the one way icons and tiles are drawn: a few flat tones in the colours of a style, with a dark line around
/// every part. What was seen of a model is kept without colours, so another style only paints it again.
namespace iconpicture
{
enum class Part : std::uint8_t
{
   None,
   Light,   //!< the pale part of a symbol
   Colour,  //!< the part in the style's colour
   Dark,    //!< drawn in the colour of the lines
};

/// \brief what one ray meets
struct Hit
{
   Hit() = default;
   Hit(Part seen, std::uint8_t seen_tone) : part(seen), tone(seen_tone & 15u)
   {
   }

   Part part : 4 = Part::None;
   std::uint8_t tone : 4 = 0;  //!< 0 lit, 1 half shade, 2 shade
};

/// \brief a square of rays, rows from the top down
struct Picture
{
   int size = 0;
   std::vector<Hit> hits;
};

struct Style
{
   bool operator==(const Style&) const = default;
   std::string name;
   std::array<glm::vec3, 3> light;   //!< tones of the light part: lit, half shade, shade; 0 to 255
   std::array<glm::vec3, 3> colour;  //!< tones of the coloured part
   glm::vec3 line;
};

/// \brief an RGBA picture, rows from the top down
struct Pixels
{
   int width = 0;
   int height = 0;
   std::vector<std::uint8_t> rgba;
};

/// \brief a picture at its final size, still without colours: how many samples of each pixel show which colour of a style.
struct Coverage
{
   static constexpr std::size_t colour_count = 7;  //!< the line, three light and three coloured tones
   int size = 0;
   int samples = 0;  //!< per pixel
   std::vector<std::array<std::uint8_t, colour_count>> pixels;
};

/// \brief the tone of a surface.
/// \param normal unit length, as the viewer sees it: x to the right, y up, z towards the viewer
std::uint8_t toneOf(const glm::vec3& normal);

/// \brief cuts a picture down to the square around what it shows; an empty one stays as it is.
Picture cropped(const Picture& picture);

/// \brief a picture as shades of grey, one byte per ray, to keep it in a file; fromGreys() reads it back.
std::vector<std::uint8_t> toGreys(const Picture& picture);
/// \return an empty picture when the number of bytes is no square
Picture fromGreys(const std::vector<std::uint8_t>& greys);

/// \brief finds the lines and smooths the edges for one size in pixels.
/// \param plain_shade only a hint of shade, for small signs
Coverage cover(const Picture& picture, int size, bool plain_shade = false);

/// \brief colours a picture in a style.
Pixels paint(const Coverage& coverage, const Style& style);

/// \brief reads the styles of resources/icons/styles.json; throws std::exception when they are not well formed.
std::vector<Style> readStyles(std::string_view json);
}  // namespace iconpicture

#endif  // ICONPICTURE_H
