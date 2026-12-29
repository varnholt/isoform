// @node weathered_pits
// @name Weathered Pits
// @category Rock
// @icon weathered_pits
// @param size float length 6 min=0.02 label="Largest pit"
// @param amount float scalar 0.45 min=0 max=1 label="Amount"
// @param depth float scalar 0.4 min=0.02 max=1 label="Depth"
// @param patches float scalar 0.7 min=0 max=1 label="In patches"
// @param grain float scalar 0.4 min=0 max=1 label="Grain"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Eats pits of all sizes into the surface, as wind, salt and rain do. It only takes material away. Depth is a part of
// the pit size. In patches gathers the pits in some places and leaves others whole; grain roughens what lies between.

// the deepest pit around p, in cells: above 0 inside a pit
float weatheredPitsCut(vec3 p, float chance, float in_patches, float patch_scale, float seed)
{
   vec3 cell = floor(p - 0.5);
   float cut = -0.2;
   for (int i = 0; i < 8; i++)
   {
      vec3 at = cell + vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      float rank = rockHash(at, seed + 1.0).x;
      if (rank >= chance)
      {
         continue;
      }
      vec3 place = patch_scale * at;
      float bare = smoothstep(-0.25, 0.35, rockNoise(0.22 * place, seed + 7.0) + 0.4 * rockNoise(0.6 * place, seed + 8.0));
      if (rank < chance * (1.0 - in_patches * bare))
      {
         float shrink = rockHash(at, seed + 2.0).x;
         float radius = mix(0.1, 0.4, shrink * shrink);
         // a pit stays within half a cell of its own, so these eight cells hold every one that can reach p
         vec3 centre = at + 0.5 + (0.5 - radius) * (2.0 * rockHash(at, seed + 3.0) - 1.0);
         cut = max(cut, radius - length(p - centre));
      }
   }
   return cut;
}

float adjust(float d, vec3 p)
{
   const float small = 0.37;
   float cell_size = size / 0.8;
   float deepest = depth * size;
   float rough = 0.06 * grain * size;
   float reach = deepest + 2.0 * rough;
   if (d > reach)
   {
      return d;
   }
   if (d < -reach)
   {
      return d + reach;
   }
   vec3 q = p / cell_size;
   // pits are not round: the space they lie in is bent
   vec3 bent = q + 0.12 * vec3(rockNoise(2.3 * q, seed + 4.0), rockNoise(2.3 * q, seed + 5.0), rockNoise(2.3 * q, seed + 6.0));
   float pits = cell_size * weatheredPitsCut(bent, amount, patches, 1.0, seed);
   pits = max(pits, cell_size * small * weatheredPitsCut(bent / small + 5.1, amount, patches, small, seed + 9.0));
   float grains = 0.5 * (1.0 + rockNoise(5.0 * q, seed + 10.0)) + 0.5 * (1.0 + rockNoise(11.0 * q, seed + 11.0));
   float ground = d + rough * grains;
   float carved = rockSmoothMax(ground, min(pits, d + deepest), 0.05 * size);
   float bent_slope = 1.0 + 0.12 * rock_noise_slope * 2.3 * 1.7;
   float ground_slope = 1.0 + 0.5 * rough * rock_noise_slope * 16.0 / cell_size;
   // nothing is added, so the plain distance is always a safe step as well
   return max(d, carved / max(bent_slope, ground_slope));
}
