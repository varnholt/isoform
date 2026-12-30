#ifndef CAMERAGUIDES_H
#define CAMERAGUIDES_H

#include <array>
#include <cstdint>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/bounds.h"

/// \brief the four crossings of the golden ratio lines, as seen in the picture.
enum class PictureCorner
{
   LowerLeft,
   LowerRight,
   UpperLeft,
   UpperRight,
};

constexpr std::size_t picture_corner_count = 4;

/// \brief the golden ratio line the horizon is put on when the camera places an object.
enum class HorizonLine
{
   Upper,
   Lower,
   Keep,  //!< the camera stays as steep as it is
};

/// \brief something of a known size drawn into the picture, to judge how large the things in it are.
enum class SizeReference
{
   None,
   Bar,   //!< an upright ruler of 1 m, or of another power of ten when that does not suit the picture
   Hand,  //!< the outline of an adult's hand
};

/// \brief lines over a picture that help to compose it; they never become part of the picture itself.
struct CameraGuides
{
   bool golden_ratio = false;
   bool thirds = false;
   std::array<bool, picture_corner_count> spirals{};  //!< golden spirals by the corner they wind into, see PictureCorner
   SizeReference size_reference = SizeReference::None;

   /// \brief returns whether there is anything to draw.
   bool any() const;

   bool operator==(const CameraGuides&) const = default;
};

namespace cameraguides
{
/// \brief a line through points of the picture, each 0..1 across and down from its top left corner.
using Stroke = std::vector<glm::vec2>;

constexpr float golden_share = 0.618034f;  //!< the longer part of a length cut by the golden ratio

/// \brief returns the name of a corner as used on the command line, such as "lower-left", and back.
const char* cornerName(PictureCorner corner);
std::optional<PictureCorner> cornerFromName(const std::string& name);

/// \brief returns where the golden ratio lines cross near a corner of the picture.
glm::vec2 crossingAt(PictureCorner corner);

/// \brief returns the name of a horizon line as used on the command line ("upper", "lower", "keep"), and back.
const char* horizonName(HorizonLine line);
std::optional<HorizonLine> horizonFromName(const std::string& name);

/// \brief returns how far down the picture the line lies, 0..1; nothing for Keep.
std::optional<float> horizonAt(HorizonLine line);

/// \brief reads a list such as "golden,thirds,spiral-lower-left"; "spiral" stands for all four spirals. The size
/// reference is not part of it. Returns nothing when a name is unknown.
std::optional<CameraGuides> linesFromText(const std::string& names);

/// \brief returns the list that linesFromText reads.
std::string linesToText(const CameraGuides& guides);

/// \brief returns the name of a size reference as used on the command line ("none", "bar", "hand"), and back.
const char* sizeReferenceName(SizeReference reference);
std::optional<SizeReference> sizeReferenceFromName(const std::string& name);

/// \brief returns the golden ratio lines, thirds and spirals.
std::vector<Stroke> compositionLines(const CameraGuides& guides);

/// \brief how a picture is seen; the matrices may be perspective or orthographic.
struct PictureView
{
   glm::mat4 view{1.0f};
   glm::mat4 projection{1.0f};
   float aspect = 1.0f;  //!< width over height
};

/// \brief returns the size reference standing to the right of the subject, as large as it would look at the subject's
/// distance, with its size written on top. It is moved into the picture where the subject leaves no room.
/// Nothing when the subject lies behind the camera.
std::vector<Stroke> sizeReferenceLines(SizeReference reference, const PictureView& view, const Bounds& subject);

/// \brief draws the lines into a picture of 8-bit RGBA rows from the top down: light lines with a dark rim, so they
/// show on any background.
void drawInto(std::span<std::uint8_t> pixels, const glm::ivec2& size, const std::vector<Stroke>& strokes);
}  // namespace cameraguides

#endif  // CAMERAGUIDES_H
