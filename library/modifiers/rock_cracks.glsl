// @node rock_cracks
// @name Rock Cracks
// @category Rock
// @icon rock_cracks
// @param spacing float length 28 min=0.1 label="Spacing"
// @param width float scalar 0.03 min=0 max=0.3 label="Width"
// @param depth float scalar 0.12 min=0.01 max=1 label="Depth"
// @param amount float scalar 0.6 min=0 max=1 label="Amount"
// @param unevenness float scalar 0.5 min=0 max=1 label="Unevenness"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Cuts wedge-shaped cracks as real rock splits: in three directions, two of them steep and one flat, each with uneven
// gaps between its cracks. It only takes material away. Width and depth are parts of the spacing; keep deep cracks for
// large shapes, as light can shine through a corner that is cracked deeper than it is thick. Amount is how many cracks
// are open; they widen, narrow and end. Unevenness makes them wander instead of running straight.

float carve(float d, vec3 p, inout float steepness)
{
   if ((d > width * spacing) || (width <= 0.0))
   {
      return d;
   }
   const float spread = 0.8;
   vec3 q = p / spacing;
   // the three directions, turned and leant differently by each seed
   vec3 turn = rockHash(vec3(1.0, 2.0, 3.0), seed);
   float around = 6.2832 * turn.x;
   float across = around + 1.1 + 0.8 * turn.y;
   float lean = 0.5 * (turn.z - 0.5);
   vec3 first = normalize(vec3(cos(around), sin(around), lean));
   vec3 second = normalize(vec3(cos(across), sin(across), 0.25 - lean));
   vec3 third = normalize(vec3(0.5 * lean, 0.3 * (turn.x - 0.5), 1.0));
   vec3 noises[3];
   for (int i = rockLoopStart(p); i < 3; i++)
   {
      noises[i] = rockNoises(((i == 0) ? 1.5 : ((i == 1) ? 8.0 : 1.1)) * q, seed + 1.0 + float(i));
   }
   vec3 wander = 0.13 * noises[0] + 0.02 * noises[1];
   vec3 rows = vec3(dot(first, q), dot(second, q) / 1.2, dot(third, q) / 1.5) + unevenness * wander;
   vec3 row = rockCells(rows, spread, seed + 3.0);
   vec3 widening = 0.9 * noises[2];
   // 1 where a crack is fully open, 0 and less where the rock is whole
   vec3 open_before = min(2.0 * (amount - rockBorders(row, 1.0, seed + 5.0) + row - 0.5) + widening, 1.0);
   vec3 open_after = min(2.0 * (amount - rockBorders(row + 1.0, 1.0, seed + 5.0) + row + 0.5) + widening, 1.0);
   vec3 cracks = max(width * open_before - rows + rockBorders(row, spread, seed + 3.0),
                     width * open_after + rows - rockBorders(row + 1.0, spread, seed + 3.0));
   float crack = max(cracks.x, max(cracks.y, cracks.z)) + width * min(d, 0.0) / (depth * spacing);
   float wander_slope = rock_noise_slope * (0.13 * 1.5 + 0.02 * 8.0);
   steepness = max(steepness, 1.0 + unevenness * wander_slope + width * (0.9 * 1.1 * rock_noise_slope + steepness / depth));
   // the lip of a crack is slightly worn
   return rockSmoothMax(d, spacing * crack, 0.3 * width * spacing);
}
