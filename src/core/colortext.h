#ifndef COLORTEXT_H
#define COLORTEXT_H

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

/// \brief colours as people and agents write them, and as scenes store them.
///
/// Scenes store colours as linear RGB, 0..1 per channel, because lighting is computed in linear light. A colour
/// picker, a hex code or a colour from the web is sRGB: written as linear numbers, the orange [0.6, 0.25, 0.03]
/// shows as a pale yellow. These helpers read sRGB colours and turn them into the linear values a scene stores.
namespace colortext
{
/// \brief converts one channel from sRGB to linear light, and back; values outside 0..1 are clamped.
float srgbToLinear(float value);
float linearToSrgb(float value);

/// \brief reads a colour written as text and returns it as linear RGB:
///   - "#ff8800" or "#f80": sRGB hex, as in a colour picker
///   - "srgb:255,136,0" (0..255) or "srgb:1,0.53,0" (0..1): sRGB numbers; read as 0..255 when one is above 1
///   - "linear:0.6,0.25,0.03" or plain "0.6,0.25,0.03": linear numbers, as stored in the scene
/// Linear numbers are not clamped (a light may be brighter than 1). Returns nothing for anything else.
std::optional<glm::vec3> parseColor(const std::string& text);

/// \brief reads a colour as a scene file may give it and returns it as linear RGB:
///   - [0.6, 0.25, 0.03]: linear numbers, as the editor saves them (missing channels keep the fallback's)
///   - "#ff8800" or any other text parseColor reads
///   - {"srgb": [255, 136, 0]} or {"srgb": [1, 0.53, 0]}: sRGB numbers, 0..255 when one is above 1
///   - {"linear": [0.6, 0.25, 0.03]}: linear numbers
/// Returns nothing for anything else.
std::optional<glm::vec3> colorFromJson(const nlohmann::json& value, const glm::vec3& fallback);

/// \brief returns true when a scene file value is a colour colorFromJson reads.
bool isColorJson(const nlohmann::json& value);

/// \brief returns a linear colour as sRGB hex ("#ff8800"), each channel clamped to 0..1 first.
std::string hexFromLinear(const glm::vec3& color);

/// \brief how scene files and the tools may write a colour, for error messages.
extern const char* const color_forms;
}  // namespace colortext

#endif  // COLORTEXT_H
