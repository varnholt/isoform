#ifndef ESCAPEMENT_H
#define ESCAPEMENT_H

/// \brief how an escapement makes a train tick. An anchor rocks on an escape wheel and lets it on by half a tooth a tick.
/// Shapes: library/primitives/escape_wheel.glsl and escape_anchor.glsl; the export has the same rules in
/// shaders/escapement.glsl.
namespace escapement
{
/// \brief how an anchor sits on a wheel that runs counterclockwise with the anchor above it.
struct Size
{
   double distance = 0.0;       //!< from the wheel's axle to the anchor's, in wheel radii
   double swing_degrees = 0.0;  //!< how far the anchor rocks to each side
   double wheel_degrees = 0.0;  //!< where a tooth points when a tick begins with the anchor in the middle
};

/// \param span teeth between the pallets
Size sizeOf(int teeth, int span);

/// \brief the fewest teeth an anchor can span without its hub touching the teeth below it.
int smallestSpan(int teeth);

/// \brief the ticks of a train, counted on its first wheel. With v = turn / tick_degrees + 0.5, a tick starts at every
/// whole v: the wheel jumps while the anchor swings over, as the sine of pi v.
struct Ticking
{
   double tick_degrees = 0.0;  //!< how far the first wheel turns in a tick; negative when the train runs the other way
   bool snaps = false;         //!< the anchor flips over and pushes a balance; otherwise it swings evenly, as a pendulum
};

/// \brief how far a first wheel that ticks stands from its even turn.
double shiftDegrees(const Ticking& ticking, double turn_degrees);

/// \brief how far the ticks have swung something at a turn of the first wheel, from -1 to 1.
/// \param snaps it flips from side to side as an anchor does that pushes a balance
double swing(const Ticking& ticking, double turn_degrees, bool snaps);

/// \brief the share of a tick in which the wheel moves.
double jump(const Ticking& ticking);
}  // namespace escapement

#endif  // ESCAPEMENT_H
