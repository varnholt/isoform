// @node surface_noise
// @name Surface Noise
// @category Surface
// @icon noise
// @param kind float count 1 choices=Value|Gradient|Cells label="Noise"
// @param scale float length 4 min=0.05 label="Scale"
// @param strength float length 0.3 label="Strength"
// @param octaves float count 3 min=1 max=8 label="Octaves"
// @param roughness float scalar 0.5 min=0.2 max=0.8 label="Roughness"
// @param seed float count 0 min=0 max=9999 label="Seed"
// @param direction float count 0 choices="Every way|X|Y|Z|Away from parent" label="Direction"
// @param stretch float scalar 4 min=1 max=50 label="Stretch"
// @param clumping float scalar 0 min=0 max=1 label="Clumping"

// Displaces the surface by 3D noise in the object's own space, so the pattern moves with the object. Scale is the
// size of one noise cell, strength how far the surface moves out (and in) at most; a negative strength swaps bumps
// and dents. Each octave adds detail half the size; roughness is how strong it is compared to the octave before (0.5:
// half as strong, higher values give a rougher, rockier surface).
//
// Direction combs the noise: along the object's X, Y or Z axis, or away from the parent (for a Skeleton along each link,
// from the parent ball towards its child; other shapes along Z). Stretch is how many times longer the noise is along
// that direction than across it: fur pile, brushed metal, wood grain. Every way keeps the noise round and ignores it.
// Clumping gathers the noise into tufts with sharp partings between them, like locks of fur or yarn.
//
// Noise changes the distance faster than one millimetre per millimetre, which would let rays step through the surface.
// Near the surface the result is divided by the steepest slope the noise can have, so every step stays short enough;
// further away than twice the strength the noise cannot reach, and the plain distance less the strength is used.

// a well mixed hash of a lattice cell and the seed (pcg3d), 0..1 per component
vec3 surfaceNoiseHash(vec3 cell, float seed)
{
   uvec3 v = uvec3(ivec3(cell) + int(seed) * ivec3(1013, 7919, 4099));
   v = v * 1664525u + 1013904223u;
   v.x += v.y * v.z;
   v.y += v.z * v.x;
   v.z += v.x * v.y;
   v ^= v >> 16u;
   v.x += v.y * v.z;
   v.y += v.z * v.x;
   v.z += v.x * v.y;
   return vec3(v) * (1.0 / 4294967295.0);
}

// one octave, -1..1: value noise (0), gradient noise (1) or cells (2, raised in the middle of each cell)
float surfaceNoiseOctave(vec3 p, int noise_kind, float noise_seed)
{
   vec3 cell = floor(p);
   vec3 f = p - cell;
   if (noise_kind == 2)
   {
      float nearest = 1.0;
      for (int i = 0; i < 27; i++)
      {
         vec3 offset = vec3(float(i % 3), float((i / 3) % 3), float(i / 9)) - 1.0;
         vec3 feature = offset + surfaceNoiseHash(cell + offset, noise_seed);
         nearest = min(nearest, length(feature - f));
      }
      return 1.0 - 2.0 * nearest;
   }
   // quintic fade, so the surface has no creases at the cell borders
   vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
   float corners[8];
   for (int i = 0; i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 h = surfaceNoiseHash(cell + corner, noise_seed);
      corners[i] = (noise_kind == 0) ? (2.0 * h.x - 1.0) : (1.4 * dot(2.0 * h - 1.0, f - corner));
   }
   float x0 = mix(mix(corners[0], corners[1], u.x), mix(corners[2], corners[3], u.x), u.y);
   float x1 = mix(mix(corners[4], corners[5], u.x), mix(corners[6], corners[7], u.x), u.y);
   return clamp(mix(x0, x1, u.z), -1.0, 1.0);
}

// the octaves added up, each weighted by roughness to the power of its number
float surfaceNoiseSum(vec3 q, int noise_kind, int count, float gain, float noise_seed)
{
   float sum = 0.0;
   float weight = 1.0;
   for (int i = 0; i < count; i++)
   {
      sum += weight * surfaceNoiseOctave(q, noise_kind, noise_seed + float(i) * 17.0);
      weight *= gain;
      q *= 2.0;
   }
   return sum;
}

// the point shortened along a unit direction (zero: left as it is), so the noise runs that many times longer that way
vec3 surfaceNoiseStretched(vec3 p, vec3 along, float times)
{
   return p + (1.0 / times - 1.0) * along * dot(along, p);
}

float adjust(float d, vec3 p)
{
   float reach = abs(strength);
   if (abs(d) > 2.0 * reach)
   {
      // too far for the noise to matter: a safe bound that skips computing it
      return d - sign(d) * reach;
   }
   int noise_kind = int(kind + 0.5);
   int count = int(clamp(octaves, 1.0, 8.0) + 0.5);
   float gain = clamp(roughness, 0.2, 0.8);
   float cell = max(scale, 0.05);
   float times = max(stretch, 1.0);
   int way = int(direction + 0.5);
   float sum = 0.0;
   // extra slope where the way turns: the weights of the directions change, at most 2 / reach each
   float turning = 0.0;
   if (way == 0)
   {
      sum = surfaceNoiseSum(p / cell, noise_kind, count, gain, seed);
   }
   else if ((way < 4) || (surface_flow_count == 0))
   {
      vec3 axis = (way < 4) ? vec3(float(way == 1), float(way == 2), float(way == 3)) : vec3(0.0, 0.0, 1.0);
      sum = surfaceNoiseSum(surfaceNoiseStretched(p, axis, times) / cell, noise_kind, count, gain, seed);
   }
   else
   {
      // the shape's own directions near p, the noise of each blended by its weight
      for (int i = 0; i < 4; i++)
      {
         vec4 flow = surface_flow[i];
         if (flow.w > 0.0)
         {
            sum += flow.w * surfaceNoiseSum(surfaceNoiseStretched(p, flow.xyz, times) / cell, noise_kind, count, gain, seed);
         }
      }
      turning = 8.0 / max(surface_flow_reach, 0.1);
   }
   float weight = 1.0;
   float weights = 0.0;
   float steepness = 0.0;
   for (int i = 0; i < count; i++)
   {
      weights += weight;
      // an octave's slope grows with its weight and its frequency, 2^i
      steepness += weight * exp2(float(i));
      weight *= gain;
   }
   // the steepest slope of one octave in noise units per cell
   float slope = (noise_kind == 2) ? 2.0 : ((noise_kind == 0) ? 4.0 : 3.0);
   float moved = strength * sum / weights;
   if (clumping > 0.0)
   {
      // folded at zero: the noise's zero lines become sharp partings, everything else rises into tufts, twice as steep
      float value = sum / weights;
      float tufts = clamp(2.0 * abs(value) - 0.5, -1.0, 1.0);
      moved = strength * mix(value, tufts, clamp(clumping, 0.0, 1.0));
      slope *= 1.0 + clamp(clumping, 0.0, 1.0);
   }
   float lipschitz = 1.0 + reach * slope * steepness / (weights * cell) + reach * turning;
   return (d - moved) / lipschitz;
}
