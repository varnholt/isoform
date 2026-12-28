#include "core/colortext.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace colortext
{
namespace
{
using json = nlohmann::json;

constexpr float byte_max = 255.0f;
constexpr int long_hex_digits = 6;
constexpr int short_hex_digits = 3;
constexpr int hex_base = 16;
constexpr int short_hex_repeat = 17;  // 0xf -> 0xff

std::optional<std::vector<float>> numbers(const std::string& text)
{
   std::vector<float> result;
   std::size_t start = 0;
   while (start <= text.size())
   {
      const auto end = std::min(text.find(',', start), text.size());
      const auto part = text.substr(start, end - start);
      char* rest = nullptr;
      const float value = std::strtof(part.c_str(), &rest);
      if (part.empty() || (rest != part.c_str() + part.size()) || !std::isfinite(value))
      {
         return std::nullopt;
      }
      result.push_back(value);
      start = end + 1;
   }
   return result;
}

std::optional<glm::vec3> fromHex(const std::string& digits)
{
   if (((digits.size() != long_hex_digits) && (digits.size() != short_hex_digits)) ||
       !std::all_of(digits.begin(), digits.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
   {
      return std::nullopt;
   }
   const auto channels = static_cast<int>(digits.size()) / 3;
   glm::vec3 color(0.0f);
   for (int i = 0; i < 3; ++i)
   {
      const auto channel = std::strtol(digits.substr(static_cast<std::size_t>(i * channels), channels).c_str(), nullptr, hex_base);
      const auto byte = (channels == 1) ? channel * short_hex_repeat : channel;
      color[i] = srgbToLinear(static_cast<float>(byte) / byte_max);
   }
   return color;
}

// sRGB numbers, 0..255 when one of them is above 1, else 0..1
std::optional<glm::vec3> fromSrgbNumbers(const std::vector<float>& values)
{
   if ((values.size() != 3) || std::any_of(values.begin(), values.end(), [](float value) { return value < 0.0f; }))
   {
      return std::nullopt;
   }
   const auto bytes = std::any_of(values.begin(), values.end(), [](float value) { return value > 1.0f; });
   glm::vec3 color(0.0f);
   for (int i = 0; i < 3; ++i)
   {
      color[i] = srgbToLinear(bytes ? values[static_cast<std::size_t>(i)] / byte_max : values[static_cast<std::size_t>(i)]);
   }
   return color;
}

std::optional<glm::vec3> fromLinearNumbers(const std::vector<float>& values)
{
   if (values.size() != 3)
   {
      return std::nullopt;
   }
   return glm::vec3(values[0], values[1], values[2]);
}

std::optional<std::vector<float>> jsonNumbers(const json& value)
{
   if (!value.is_array())
   {
      return std::nullopt;
   }
   std::vector<float> result;
   for (const auto& entry : value)
   {
      if (!entry.is_number())
      {
         return std::nullopt;
      }
      result.push_back(entry.get<float>());
   }
   return result;
}

std::string trimmed(const std::string& text)
{
   const auto first = text.find_first_not_of(" \t");
   const auto last = text.find_last_not_of(" \t");
   return (first == std::string::npos) ? std::string() : text.substr(first, last - first + 1);
}
}  // namespace

const char* const color_forms =
   "a colour is \"#ff8800\" (sRGB hex, as in a colour picker), {\"srgb\": [255, 136, 0]} (sRGB, 0..255 or 0..1) or "
   "[0.95, 0.25, 0] (linear RGB 0..1, as the editor saves it)";

float srgbToLinear(float value)
{
   value = std::clamp(value, 0.0f, 1.0f);
   return (value <= 0.04045f) ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

float linearToSrgb(float value)
{
   value = std::clamp(value, 0.0f, 1.0f);
   return (value <= 0.0031308f) ? 12.92f * value : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

std::optional<glm::vec3> parseColor(const std::string& raw)
{
   const auto text = trimmed(raw);
   if (text.starts_with('#'))
   {
      return fromHex(text.substr(1));
   }
   constexpr std::string_view srgb_prefix = "srgb:";
   constexpr std::string_view linear_prefix = "linear:";
   if (text.starts_with(srgb_prefix))
   {
      const auto values = numbers(trimmed(text.substr(srgb_prefix.size())));
      return values ? fromSrgbNumbers(*values) : std::nullopt;
   }
   const auto linear = text.starts_with(linear_prefix) ? trimmed(text.substr(linear_prefix.size())) : text;
   const auto values = numbers(linear);
   return values ? fromLinearNumbers(*values) : std::nullopt;
}

std::optional<glm::vec3> colorFromJson(const json& value, const glm::vec3& fallback)
{
   if (value.is_string())
   {
      return parseColor(value.get<std::string>());
   }
   if (value.is_array())
   {
      // the editor's own form: linear numbers; a short list keeps the fallback's other channels, as before
      const auto values = jsonNumbers(value);
      if (!values)
      {
         return std::nullopt;
      }
      auto color = fallback;
      for (std::size_t i = 0; (i < 3) && (i < values->size()); ++i)
      {
         color[static_cast<int>(i)] = (*values)[i];
      }
      return color;
   }
   if (value.is_object() && (value.size() == 1))
   {
      if (const auto found = value.find("srgb"); found != value.end())
      {
         const auto values = jsonNumbers(*found);
         return values ? fromSrgbNumbers(*values) : std::nullopt;
      }
      if (const auto found = value.find("linear"); found != value.end())
      {
         const auto values = jsonNumbers(*found);
         return values ? fromLinearNumbers(*values) : std::nullopt;
      }
   }
   return std::nullopt;
}

bool isColorJson(const json& value)
{
   return colorFromJson(value, glm::vec3(0.0f)).has_value();
}

std::string hexFromLinear(const glm::vec3& color)
{
   std::array<char, 8> text{};
   const auto byte = [&](int i) { return static_cast<int>(std::lround(linearToSrgb(color[i]) * byte_max)); };
   std::snprintf(text.data(), text.size(), "#%02x%02x%02x", byte(0), byte(1), byte(2));
   return text.data();
}
}  // namespace colortext
