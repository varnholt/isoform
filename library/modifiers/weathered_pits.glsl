// @node weathered_pits
// @name Weathered Pits
// @category Rock
// @icon weathered_pits
// @param size float length 8 min=0.02 label="Largest pit"
// @param amount float scalar 0.6 min=0 max=1 label="Amount"
// @param depth float scalar 0.4 min=0.02 max=1 label="Depth"
// @param patches float scalar 0.7 min=0 max=1 label="In patches"
// @param grain float scalar 0.4 min=0 max=1 label="Grain"
// @param seed float count 0 min=0 max=9999 label="Seed"
// @param evenness float scalar 0 min=0 max=1 label="Even sizes"

// Eats pits of all sizes into the surface, as wind, salt and rain do. It only takes material away. Depth is a part of
// the pit size. In patches gathers the pits in some places and leaves others whole; grain roughens what lies between.
// Even sizes makes the small pits as large as the largest, so that they lie close together like a honeycomb.

// the deepest pit around p, in cells: above 0 inside a pit; bare makes all pits smaller by that much
float weatheredPitsCut(vec3 p, float chance, float bare, float even, float seed)
{
   vec3 cell = floor(p - 0.5);
   float cut = -0.2;
   for (int i = rockLoopStart(p); i < 8; i++)
   {
      vec3 at = cell + vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 place = rockHash(at, seed + 3.0);
      vec3 kind = rockHash(at, seed + 1.0);
      float radius = (kind.x < chance) ? mix(0.1, 0.38, mix(kind.y * kind.y, 1.0, even)) : 0.0;
      // a pit and its worn rim stay within its own cell, so these eight cells hold every one that can reach p
      vec3 centre = at + 0.5 + (0.435 - radius) * (2.0 * place - 1.0);
      cut = max(cut, ((radius > 0.0) ? radius : -0.2) - length(p - centre));
   }
   return cut - bare;
}

float carve(float d, vec3 p, inout float steepness)
{
   const float small = 0.37;
   float cell_size = size / 0.8;
   float deepest = depth * size;
   float rough = 0.06 * grain * size;
   if (d > deepest + 2.0 * rough)
   {
      return d;
   }
   vec3 q = p / cell_size;
   // pits are not round: the space they lie in is bent
   vec3 noises[4];
   for (int i = rockLoopStart(p); i < 4; i++)
   {
      noises[i] = rockNoises(((i < 2) ? ((i == 0) ? 2.3 : 0.25) : ((i == 2) ? 5.0 : 11.0)) * q, seed + 4.0 + float(i));
   }
   vec3 bent = q + 0.12 * noises[0];
   vec3 places = noises[1];
   float bare = 0.35 * patches * smoothstep(-0.3, 0.4, places.x + 0.3 * places.y);
   float pits = -cell_size;
   for (int i = rockLoopStart(p); i < 2; i++)
   {
      float scale = (i == 0) ? 1.0 : small;
      pits = max(pits, cell_size * scale * weatheredPitsCut(bent / scale + 5.1 * float(i), amount, bare, evenness, seed + 9.0 * float(i)));
   }
   float grains = 1.0 + 0.5 * (noises[2].x + noises[3].x);
   float ground = d + rough * grains;
   float bent_slope = 1.0 + 0.12 * rock_noise_slope * 2.3 * 1.7 + 0.35 * patches * 2.2 * 1.3 * rock_noise_slope * 0.25;
   float ground_slope = steepness + 0.5 * rough * rock_noise_slope * 16.0 / cell_size;
   steepness = max(bent_slope, ground_slope);
   return rockSmoothMax(ground, min(pits, d + deepest), 0.03 * size);
}
