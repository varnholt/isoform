// Shared by the rock modifiers and masks in library/: random numbers, noise and broken faces whose steepest slope is
// known, so each modifier can shorten its distance by exactly as much as it needs.

// the most rockNoise and rockFacets can change per cell
const float rock_noise_slope = 3.0;
const float rock_facets_slope = 3.5;

// a well mixed hash of a lattice cell and the seed (pcg3d), 0..1 per component
vec3 rockHash(vec3 cell, float seed)
{
   uvec3 v = uvec3(ivec3(cell) + int(seed) * ivec3(1619, 6971, 3571));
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

// smooth value noise, -1..1
float rockNoise(vec3 p, float seed)
{
   vec3 cell = floor(p);
   vec3 f = p - cell;
   vec3 u = f * f * (3.0 - 2.0 * f);
   float sum = 0.0;
   for (int i = 0; i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 share = mix(1.0 - u, u, corner);
      sum += share.x * share.y * share.z * rockHash(cell + corner, seed).x;
   }
   return 2.0 * sum - 1.0;
}

// the larger of both with a rounded change over k; it never grows faster than a and b do
float rockSmoothMax(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0);
   return max(a, b) + ((k > 0.0) ? (h * h / (4.0 * k)) : 0.0);
}

// where border i of an uneven row of cells lies: spread 0..1 moves it by up to half that much either way
float rockBorder(float i, float spread, float seed)
{
   return i + spread * (rockHash(vec3(i, 17.0, 5.0), seed).x - 0.5);
}

// the uneven cell x lies in: its number, its start and its end
vec3 rockCell(float x, float spread, float seed)
{
   float i = floor(x);
   float start = rockBorder(i, spread, seed);
   float end = rockBorder(i + 1.0, spread, seed);
   if (x < start)
   {
      return vec3(i - 1.0, rockBorder(i - 1.0, spread, seed), start);
   }
   if (x >= end)
   {
      return vec3(i + 1.0, end, rockBorder(i + 2.0, spread, seed));
   }
   return vec3(i, start, end);
}

// Flat faces that meet in sharp edges. x: random heights 0..1 at the corners of uneven cells, joined by flat pieces
// (each cell is six tetrahedra); y: how far a ball bulges over its flat facets here, for a ball of radius 0.5.
// wear 0..1 rounds the edges.
vec2 rockFacets(vec3 p, float wear, float seed)
{
   vec3 a = rockCell(p.x, 0.5, seed + 1.0);
   vec3 b = rockCell(p.y, 0.5, seed + 2.0);
   vec3 c = rockCell(p.z, 0.5, seed + 3.0);
   vec3 cell = vec3(a.x, b.x, c.x);
   vec3 start = vec3(a.y, b.y, c.y);
   vec3 size = vec3(a.z, b.z, c.z) - start;
   vec3 f = clamp((p - start) / size, 0.0, 1.0);
   // from the first corner to the last along the axes, the furthest one first
   vec3 first = (f.x >= f.y) ? ((f.x >= f.z) ? vec3(1, 0, 0) : vec3(0, 0, 1)) : ((f.y >= f.z) ? vec3(0, 1, 0) : vec3(0, 0, 1));
   vec3 last = (f.x < f.y) ? ((f.x < f.z) ? vec3(1, 0, 0) : vec3(0, 0, 1)) : ((f.y < f.z) ? vec3(0, 1, 0) : vec3(0, 0, 1));
   float high = max(f.x, max(f.y, f.z));
   float low = min(f.x, min(f.y, f.z));
   float middle = f.x + f.y + f.z - high - low;
   float flat_height = (1.0 - high) * rockHash(cell, seed).x + (high - middle) * rockHash(cell + first, seed).x +
                       (middle - low) * rockHash(cell + 1.0 - last, seed).x + low * rockHash(cell + 1.0, seed).x;
   vec3 bulge = f * (1.0 - f) * size * size;
   if (wear <= 0.0)
   {
      return vec2(flat_height, bulge.x + bulge.y + bulge.z);
   }
   vec3 u = f * f * (3.0 - 2.0 * f);
   float round_height = 0.0;
   for (int i = 0; i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 share = mix(1.0 - u, u, corner);
      round_height += share.x * share.y * share.z * rockHash(cell + corner, seed).x;
   }
   return vec2(mix(flat_height, round_height, wear), (1.0 - wear) * (bulge.x + bulge.y + bulge.z));
}

// the direction rock layers are stacked in: tilted from upright by tilt degrees, towards direction degrees round z
vec3 rockLayerAxis(float tilt, float direction)
{
   float t = radians(tilt);
   float r = radians(direction);
   return vec3(sin(t) * cos(r), sin(t) * sin(r), cos(t));
}

// how high p lies in the stack, in layers; unevenness makes the layers wavy
float rockLayerHeight(vec3 p, float thickness, vec3 axis, float unevenness, float seed)
{
   return dot(axis, p) / thickness + 0.8 * unevenness * rockNoise(p / (5.0 * thickness), seed + 11.0);
}

// how unequal the layers' thicknesses are
const float rock_layer_spread = 0.7;
