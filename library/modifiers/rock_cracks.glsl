// @node rock_cracks
// @name Rock Cracks
// @category Rock
// @icon rock_cracks
// @param spacing float length 28 min=0.1 label="Spacing"
// @param width float scalar 0.05 min=0 max=0.3 label="Width"
// @param depth float scalar 0.35 min=0.01 max=1 label="Depth"
// @param amount float scalar 0.55 min=0 max=1 label="Amount"
// @param unevenness float scalar 0.6 min=0 max=1 label="Unevenness"
// @param stretch float scalar 1.6 min=0.2 max=5 label="Stretch upwards"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Cuts wedge-shaped cracks between irregular blocks. It only takes material away. Width and depth are parts of the
// spacing. Amount is how much of the cracks is open: they widen, narrow and end. Stretch above 1 makes the blocks taller
// than wide, so more cracks run upwards; below 1 they lie flat.

// how far p is from the nearest border between irregular cells
float rockCracksBorder(vec3 p, float seed)
{
   vec3 cell = floor(p);
   vec3 f = p - cell;
   vec3 points[27];
   vec3 nearest = vec3(9.0);
   for (int i = 0; i < 27; i++)
   {
      vec3 offset = vec3(float(i % 3), float((i / 3) % 3), float(i / 9)) - 1.0;
      points[i] = offset + rockHash(cell + offset, seed) - f;
      if (dot(points[i], points[i]) < dot(nearest, nearest))
      {
         nearest = points[i];
      }
   }
   float border = 1.0;
   for (int i = 0; i < 27; i++)
   {
      vec3 between = points[i] - nearest;
      float gap = length(between);
      if (gap > 0.0001)
      {
         border = min(border, dot(0.5 * (points[i] + nearest), between) / gap);
      }
   }
   return border;
}

float adjust(float d, vec3 p)
{
   float reach = depth * spacing;
   if ((d > width * spacing) || (width <= 0.0))
   {
      return d;
   }
   if (d < -reach)
   {
      return max(d, min(d + reach, 0.0));
   }
   vec3 q = p / spacing;
   // cracks wander and are never quite straight
   vec3 wander = vec3(rockNoise(2.0 * q, seed + 1.0), rockNoise(2.0 * q, seed + 2.0), rockNoise(2.0 * q, seed + 3.0));
   wander += 0.35 * vec3(rockNoise(7.0 * q, seed + 4.0), rockNoise(7.0 * q, seed + 5.0), rockNoise(7.0 * q, seed + 6.0));
   vec3 blocks = (q + 0.12 * unevenness * wander) / vec3(1.0, 1.0, stretch);
   float narrow = min(1.0, stretch);
   float border = narrow * rockCracksBorder(blocks, seed);
   // 1 where a crack is fully open, 0 and less where the rock is whole
   float open = min(1.4 * (2.0 * amount - 1.0) + 0.6 + 1.2 * rockNoise(1.3 * q, seed + 7.0), 1.0);
   float crack = width * (open + min(d, 0.0) / reach) - border;
   float border_slope = 1.0 + 0.12 * unevenness * rock_noise_slope * 1.7 * (2.0 + 0.35 * 7.0);
   float steepest = border_slope + width * (1.2 * 1.3 * rock_noise_slope + 1.0 / depth);
   // the lip of a crack is slightly worn
   float carved = rockSmoothMax(d, spacing * crack, 0.5 * width * spacing);
   // nothing is added, so the plain distance is always a safe step as well
   return max(d, carved / steepest);
}
