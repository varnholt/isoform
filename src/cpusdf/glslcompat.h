#ifndef GLSLCOMPAT_H
#define GLSLCOMPAT_H

// Swizzles with more than one component arrive as sw<...>(v) and swset<...>(v, value) (glm's swizzle proxies do not
// work with template functions). Lets node GLSL (library/*.glsl, after tools/glsl_to_cpp.py) compile as C++: glm with swizzles provides the
// vector types and most built-ins; this header adds the GLSL spellings glm lacks and scalar overloads that accept the int arguments GLSL
// converts implicitly.

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <array>
#include <cmath>

namespace glslcpu
{
using glm::bvec2;
using glm::bvec3;
using glm::ivec2;
using glm::ivec3;
using glm::mat2;
using glm::mat3;
using glm::mat4;
using glm::vec2;
using glm::vec3;
using glm::vec4;

using namespace glm;

// scalar versions taking float, so mixed int/float calls convert as in GLSL
inline float min(float a, float b)
{
   return a < b ? a : b;
}
inline float max(float a, float b)
{
   return a > b ? a : b;
}
inline int min(int a, int b)
{
   return a < b ? a : b;
}
inline int max(int a, int b)
{
   return a > b ? a : b;
}
inline float clamp(float x, float lo, float hi)
{
   return min(max(x, lo), hi);
}
inline int clamp(int x, int lo, int hi)
{
   return min(max(x, lo), hi);
}
inline float abs(float x)
{
   return std::fabs(x);
}
inline int abs(int x)
{
   return x < 0 ? -x : x;
}
inline float sign(float x)
{
   return float((0.0f < x) - (x < 0.0f));
}
inline float floor(float x)
{
   return std::floor(x);
}
inline float ceil(float x)
{
   return std::ceil(x);
}
inline float fract(float x)
{
   return x - std::floor(x);
}
inline float round(float x)
{
   return std::round(x);
}
inline float trunc(float x)
{
   return std::trunc(x);
}
inline float mod(float x, float y)
{
   return x - y * std::floor(x / y);
}
inline float mix(float a, float b, float t)
{
   return a + (b - a) * t;
}
inline float step(float edge, float x)
{
   return x < edge ? 0.0f : 1.0f;
}
inline float smoothstep(float e0, float e1, float x)
{
   const float t = clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
   return t * t * (3.0f - 2.0f * t);
}
inline float sqrt(float x)
{
   return std::sqrt(x);
}
inline float inversesqrt(float x)
{
   return 1.0f / std::sqrt(x);
}
inline float pow(float x, float y)
{
   return std::pow(x, y);
}
inline float exp(float x)
{
   return std::exp(x);
}
inline float exp2(float x)
{
   return std::exp2(x);
}
inline float log(float x)
{
   return std::log(x);
}
inline float log2(float x)
{
   return std::log2(x);
}
inline float sin(float x)
{
   return std::sin(x);
}
inline float cos(float x)
{
   return std::cos(x);
}
inline float tan(float x)
{
   return std::tan(x);
}
inline float asin(float x)
{
   return std::asin(x);
}
inline float acos(float x)
{
   return std::acos(x);
}
inline float atan(float y, float x)
{
   return std::atan2(y, x);
}
inline float atan(float x)
{
   return std::atan(x);
}
inline float sinh(float x)
{
   return std::sinh(x);
}
inline float cosh(float x)
{
   return std::cosh(x);
}
inline float tanh(float x)
{
   return std::tanh(x);
}
inline float radians(float x)
{
   return x * 0.017453292519943295f;
}
inline float degrees(float x)
{
   return x * 57.29577951308232f;
}
inline float length(float x)
{
   return std::fabs(x);
}
inline float dot(float a, float b)
{
   return a * b;
}
inline float distance(float a, float b)
{
   return std::fabs(a - b);
}

// vector forms with a scalar second argument as GLSL allows
template <glm::length_t L>
glm::vec<L, float> min(const glm::vec<L, float>& a, float b)
{
   return glm::min(a, glm::vec<L, float>(b));
}
template <glm::length_t L>
glm::vec<L, float> max(const glm::vec<L, float>& a, float b)
{
   return glm::max(a, glm::vec<L, float>(b));
}
template <glm::length_t L>
glm::vec<L, float> clamp(const glm::vec<L, float>& x, float lo, float hi)
{
   return glm::clamp(x, lo, hi);
}
template <glm::length_t L>
glm::vec<L, float> mix(const glm::vec<L, float>& a, const glm::vec<L, float>& b, float t)
{
   return glm::mix(a, b, t);
}
template <glm::length_t L>
glm::vec<L, float> step(float edge, const glm::vec<L, float>& x)
{
   return glm::step(glm::vec<L, float>(edge), x);
}
template <glm::length_t L>
glm::vec<L, float> smoothstep(float e0, float e1, const glm::vec<L, float>& x)
{
   return glm::smoothstep(glm::vec<L, float>(e0), glm::vec<L, float>(e1), x);
}
template <glm::length_t L>
glm::vec<L, float> mod(const glm::vec<L, float>& x, float y)
{
   return x - y * glm::floor(x / y);
}
template <glm::length_t L>
glm::vec<L, float> mod(const glm::vec<L, float>& x, const glm::vec<L, float>& y)
{
   return x - y * glm::floor(x / y);
}
template <glm::length_t L>
glm::vec<L, float> atan(const glm::vec<L, float>& y, const glm::vec<L, float>& x)
{
   return glm::atan(y, x);
}

template <int... I, class V>
auto sw(const V& v)
{
   using T = typename V::value_type;
   return glm::vec<sizeof...(I), T>(v[I]...);
}

template <int... I, class V, class W>
void swset(V& v, const W& value)
{
   int k = 0;
   ((v[I] = value[k++]), ...);
}

using uint = unsigned int;

// globals of shaders/surface*.glsl that distance code touches: which part of a shape the point is on (for looks,
// written and ignored here) and the circle constant
inline thread_local float surface_part = 0.0f;
constexpr float surface_tau = 6.2831853f;
/// \brief what a pattern reads (shaders/surface.glsl), without surface coordinates: reliefs pass the point as both
/// positions and no normal
struct SurfaceInfo
{
   vec3 position;
   vec3 local;
   vec3 normal;
};
}  // namespace glslcpu

#endif  // GLSLCOMPAT_H
