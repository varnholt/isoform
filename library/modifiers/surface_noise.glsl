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

// Displaces the surface by 3D noise in the object's own space, so the pattern moves with the object. Scale is the
// size of one noise cell, strength how far the surface moves out (and in) at most; a negative strength swaps bumps
// and dents. Each octave adds detail half the size; roughness is how strong it is compared to the octave before (0.5:
// half as strong, higher values give a rougher, rockier surface).
//
// The surface is where the distance less the noise is zero, but that difference is not the distance to it: noise changes
// faster than one millimetre per millimetre. The result is the longest way that is certain to stay clear of the surface.
// Along that way every octave can only rise as fast as its slope here, its bend and its steepest slope allow, and never
// above its own strength. It is never too long, and shorter than the real distance mostly on steep slopes and where many
// octaves could all rise at once.

// the steepest slope and the strongest bend one octave can have, in noise units per cell, for any corner values
const vec2 SURFACE_NOISE_VALUE_LIMITS = vec2(3.75, 14.1);
const vec2 SURFACE_NOISE_GRADIENT_LIMITS = vec2(6.5, 24.3);
const vec2 SURFACE_NOISE_CELL_LIMITS = vec2(2.0, 0.0);
const int SURFACE_NOISE_MAX_OCTAVES = 8;
const int SURFACE_NOISE_DISTANCE_STEPS = 6;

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

// one octave: the noise, -1..1 (x), and how steep it is here (y); value noise (0), gradient noise (1) or cells (2,
// raised in the middle of each cell)
vec2 surfaceNoiseOctave(vec3 p, int noise_kind, float noise_seed)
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
      return vec2(1.0 - 2.0 * nearest, SURFACE_NOISE_CELL_LIMITS.x);
   }
   // quintic fade, so the surface has no creases at the cell borders
   vec3 fade = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
   vec3 fade_slope = 30.0 * f * f * (f - 1.0) * (f - 1.0);
   float value = 0.0;
   vec3 slope = vec3(0.0);
   for (int i = 0; i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 h = 2.0 * surfaceNoiseHash(cell + corner, noise_seed) - 1.0;
      vec3 share = mix(1.0 - fade, fade, corner);
      vec3 share_slope = (2.0 * corner - 1.0) * fade_slope * share.yzx * share.zxy;
      float weight = share.x * share.y * share.z;
      float corner_value = (noise_kind == 0) ? h.x : (1.4 * dot(h, f - corner));
      value += weight * corner_value;
      slope += share_slope * corner_value;
      if (noise_kind == 1)
      {
         slope += 1.4 * weight * h;
      }
   }
   return vec2(clamp(value, -1.0, 1.0), length(slope));
}

// how far an octave can rise within a distance. octave: the room up to its strength, its slope here, its steepest slope
// and its bend, all in mm
float surfaceNoiseRise(vec4 octave, float within)
{
   float bending = (octave.w > 0.0) ? min(within, (octave.z - octave.y) / octave.w) : 0.0;
   float rise = octave.z * (within - bending) + (octave.y + 0.5 * octave.w * bending) * bending;
   return min(octave.x, rise);
}

// the longest way that is certain to stay clear of the surface; gap: how far the noise is from reaching the point
float surfaceNoiseClearance(float gap, vec4 octave_limits[SURFACE_NOISE_MAX_OCTAVES], int count)
{
   float clear = 0.0;
   float longest = gap;
   for (int step_index = 0; step_index < SURFACE_NOISE_DISTANCE_STEPS; step_index++)
   {
      float left = gap - clear;
      float steepest = 1.0;
      for (int i = 0; i < count; i++)
      {
         vec4 octave = octave_limits[i];
         float rise = surfaceNoiseRise(octave, clear);
         left -= rise;
         steepest += (rise < octave.x) ? min(octave.z, octave.y + octave.w * longest) : 0.0;
      }
      longest = clear + left;
      clear += left / steepest;
   }
   return clear;
}

float adjust(float d, vec3 p)
{
   float reach = abs(strength);
   // too far for the noise to matter: a safe bound that skips computing it
   float beyond_reach = d - sign(d) * reach;
   float far_end = 4.0 * reach;
   if (abs(d) >= far_end)
   {
      return beyond_reach;
   }
   int noise_kind = int(kind + 0.5);
   int count = int(clamp(octaves, 1.0, float(SURFACE_NOISE_MAX_OCTAVES)) + 0.5);
   float gain = clamp(roughness, 0.2, 0.8);
   vec2 limits = (noise_kind == 2) ? SURFACE_NOISE_CELL_LIMITS
                                   : ((noise_kind == 0) ? SURFACE_NOISE_VALUE_LIMITS : SURFACE_NOISE_GRADIENT_LIMITS);
   float weights = 0.0;
   float weight = 1.0;
   for (int i = 0; i < count; i++)
   {
      weights += weight;
      weight *= gain;
   }
   vec2 noise[SURFACE_NOISE_MAX_OCTAVES];
   float height = 0.0;
   weight = strength / weights;
   float cells_per_mm = 1.0 / max(scale, 0.05);
   for (int i = 0; i < count; i++)
   {
      noise[i] = surfaceNoiseOctave(p * cells_per_mm, noise_kind, seed + float(i) * 17.0);
      height += weight * noise[i].x;
      weight *= gain;
      cells_per_mm *= 2.0;
   }
   float raised = d - height;
   // outside, the surface is met where the noise rises, inside where it falls
   float toward = (raised < 0.0) ? -1.0 : 1.0;
   vec4 octave_limits[SURFACE_NOISE_MAX_OCTAVES];
   weight = strength / weights;
   cells_per_mm = 1.0 / max(scale, 0.05);
   for (int i = 0; i < count; i++)
   {
      float size = abs(weight);
      float steepest = size * cells_per_mm * limits.x;
      octave_limits[i] = vec4(max(size - toward * weight * noise[i].x, 0.0),
                              min(size * cells_per_mm * noise[i].y, steepest),
                              steepest,
                              size * cells_per_mm * cells_per_mm * limits.y);
      weight *= gain;
      cells_per_mm *= 2.0;
   }
   float clear = toward * surfaceNoiseClearance(abs(raised), octave_limits, count);
   return mix(clear, beyond_reach, smoothstep(0.5 * far_end, far_end, abs(d)));
}
