// Shared by the rock modifiers and masks in library/: random numbers, noise and broken faces whose steepest slope is
// known, so each modifier can shorten its distance by exactly as much as it needs.

// the most one of rockNoises and rockFacets can change per cell
const float rock_noise_slope = 3.0;
const float rock_facets_slope = 3.5;

// Always 0, but the compiler cannot know: loops that start here stay loops instead of being written out once per turn,
// which makes shaders with several rocks build many times faster.
int rockLoopStart(vec3 p)
{
   return int(min(abs(p.x), 0.0));
}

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

// three independent smooth value noises at once, -1..1 each
vec3 rockNoises(vec3 p, float seed)
{
   vec3 cell = floor(p);
   vec3 f = p - cell;
   vec3 u = f * f * (3.0 - 2.0 * f);
   vec3 sum = vec3(0.0);
   for (int i = rockLoopStart(p); i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 share = mix(1.0 - u, u, corner);
      sum += share.x * share.y * share.z * rockHash(cell + corner, seed);
   }
   return 2.0 * sum - 1.0;
}

// the larger of both with a rounded change over k; it never grows faster than a and b do
float rockSmoothMax(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0);
   return max(a, b) + ((k > 0.0) ? (h * h / (4.0 * k)) : 0.0);
}

// where border i of an uneven row of cells lies, for three rows at once: spread 0..1 moves it by up to half that much
vec3 rockBorders(vec3 i, float spread, float seed)
{
   uvec3 v = uvec3(ivec3(i)) * 747796405u + uvec3(ivec3(int(seed)) + ivec3(11, 5003, 9007)) * 2891336453u;
   v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
   v = (v >> 22u) ^ v;
   return i + spread * (vec3(v) * (1.0 / 4294967295.0) - 0.5);
}

// the number of the uneven cell x lies in, for three rows at once; it starts at its border and ends at the next one
vec3 rockCells(vec3 x, float spread, float seed)
{
   vec3 i = floor(x);
   vec3 before = 1.0 - step(rockBorders(i, spread, seed), x);
   vec3 after = step(rockBorders(i + 1.0, spread, seed), x);
   return i - before + after;
}

// Flat faces that meet in sharp edges. x: random heights 0..1 at the corners of uneven cells, joined by flat pieces
// (each cell is six tetrahedra); y: how far a ball bulges over its flat facets here, for a ball of radius 0.5.
// wear 0..1 rounds the edges.
vec2 rockFacets(vec3 p, float wear, float seed)
{
   const float spread = 0.5;
   vec3 cell = rockCells(p, spread, seed);
   vec3 start = rockBorders(cell, spread, seed);
   vec3 size = rockBorders(cell + 1.0, spread, seed) - start;
   vec3 f = clamp((p - start) / size, 0.0, 1.0);
   vec3 u = f * f * (3.0 - 2.0 * f);
   float height = 0.0;
   for (int i = rockLoopStart(p); i < 8; i++)
   {
      vec3 corner = vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      // a corner's share of the tetrahedron p lies in; 0 for the corners of the others
      vec3 on = mix(vec3(1.0), f, corner);
      vec3 off = mix(f, vec3(0.0), corner);
      float flat_share = max(min(on.x, min(on.y, on.z)) - max(off.x, max(off.y, off.z)), 0.0);
      vec3 round_share = mix(1.0 - u, u, corner);
      height += mix(flat_share, round_share.x * round_share.y * round_share.z, wear) * rockHash(cell + corner, seed).x;
   }
   vec3 bulge = f * (1.0 - f) * size * size;
   return vec2(height, (1.0 - wear) * (bulge.x + bulge.y + bulge.z));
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
   return dot(axis, p) / thickness + 0.8 * unevenness * rockNoises(p / (5.0 * thickness), seed + 11.0).x;
}

// how unequal the layers' thicknesses are
const float rock_layer_spread = 0.7;

// the borders of the layer number i: where it starts and where the next one starts, in layers
float rockLayerStart(float i, float seed)
{
   return rockBorders(vec3(i), rock_layer_spread, seed).x;
}
