// the turn of a first wheel that ticks and the swing of what the ticks push; the same rules as src/core/escapement.cpp
float escapementTurn(float turn, float tick_degrees, float jump)
{
   float tick = turn / tick_degrees + 0.5;
   float moved = min(fract(tick) / jump, 1.0);
   return tick_degrees * (floor(tick) - 1.0 + moved * moved * (3.0 - 2.0 * moved));
}

float escapementSwing(float turn, float tick_degrees, bool snaps)
{
   float even = sin(3.14159265 * mod(turn / tick_degrees + 0.5, 2.0));
   return snaps ? clamp(4.0 * even, -1.0, 1.0) : even;
}

