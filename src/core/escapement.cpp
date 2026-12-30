#include "core/escapement.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double degrees_per_radian = 180.0 / std::numbers::pi;
}  // namespace

namespace escapement
{
Size sizeOf(int teeth, int span)
{
   const double pitch = 2.0 * std::numbers::pi / teeth;
   const double half_angle = 0.5 * (span - 0.5) * pitch;  // between the pallets, seen from the wheel
   const double reach = std::tan(half_angle);
   // the teeth pass the pallets at a right angle to the line to the pivot, so the pallets hold them without a push
   const double distance = 1.0 / std::cos(half_angle);
   // where the tooth meets the outer corner of the first pallet
   const double corner = reach + 0.15 * pitch;
   const double seen = std::acos((1.0 + distance * distance - corner * corner) / (2.0 * distance));
   return {distance, 0.192 * pitch / reach * degrees_per_radian, 90.0 - (seen - 0.5 * pitch) * degrees_per_radian};
}

int smallestSpan(int teeth)
{
   constexpr double hub = 0.2;  // the hub's radius in tooth pitches, as in escape_anchor.glsl
   const double pitch = 2.0 * std::numbers::pi / teeth;
   return static_cast<int>(std::ceil(0.5 + std::sqrt(8.0 * hub / pitch)));
}

double jump(const Ticking& ticking)
{
   return ticking.snaps ? 0.1 : 0.25;
}

double shiftDegrees(const Ticking& ticking, double turn_degrees)
{
   const double tick = turn_degrees / ticking.tick_degrees + 0.5;
   const double whole = std::floor(tick);
   const double moved = std::min((tick - whole) / jump(ticking), 1.0);
   return ticking.tick_degrees * (whole - 1.0 + moved * moved * (3.0 - 2.0 * moved)) - turn_degrees;
}

double swing(const Ticking& ticking, double turn_degrees, bool snaps)
{
   constexpr double flip = 4.0;  // how much faster than an even swing it crosses the middle
   const double even = std::sin(std::numbers::pi * (turn_degrees / ticking.tick_degrees + 0.5));
   return snaps ? std::clamp(flip * even, -1.0, 1.0) : even;
}
}  // namespace escapement
