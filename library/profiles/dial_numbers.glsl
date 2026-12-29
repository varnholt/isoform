// @node dial_numbers
// @name Dial Numbers
// @category 2D
// @create radius(ring_radius)
// @param text text scalar "12 1 2 3 4 5 6 7 8 9 10 11" label="Numbers or words"
// @param ring_radius float length 30 min=0.1 label="Radius (middle of the numbers)"
// @param size float length 6 min=0.1 label="Number height"
// @param spacing float scalar 0 min=-0.5 max=2 label="Extra spacing"
// @param facing float count 0 choices=Upright|Outwards|Readable label="Facing"
// @param start_angle float angle 0 label="First number at"
// @param sweep_angle float angle 360 min=1 max=360 label="Sweep"
// Numbers or words round a circle, for dials, gauges and knobs: write them with spaces between, such as XII I II III, or
// 0 20 40 60 for a speedometer. They go clockwise from the first one, 0 degrees is up (+Y); a sweep below 360 puts the
// last one at its end. Outwards turns their heads outwards, Readable also turns those of the lower half over.
// src/core/textoutline.cpp lays the letters out in number heights; the size scales them here.

float sdf2d(vec2 p)
{
   if (pointListPieceCount(text) == 0)
   {
      return 1e9;
   }
   return pointListDistance(text, p / size) * size;
}
