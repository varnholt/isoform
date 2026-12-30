// Ground that rises around the objects in it, for operations with a surround() entry (see union_heap). Before the ground
// and an object meet, every part of the object is measured twice near the ground: next to the point, and above it.

const float HEAP_SHARE = 0.25;   // a heap is at most this share of how far the object sticks out of the ground
const float HEAP_MEETING = 1.3;  // where heaps meet they stand higher than each alone, by about this much

float heap_height_limit = 0.0;  // the settings, in the units of the group that holds the ground
float heap_width_limit = 0.0;
float heap_unevenness = 0.0;
float heap_ground = 0.0;      // how high the point is above the bare ground
float heap_shortening = 1.0;  // how much longer that is than the safe distance
float heap_rise = 0.0;        // how high the ground stands here, from all parts so far
float heap_share = 0.0;       // how far up the slope the point is: 0 at its end, 1 at the object

float heapTop()
{
   return heap_height_limit * (1.0 + heap_unevenness) * HEAP_MEETING;
}

float heapReach()
{
   return max(heap_width_limit, 1e-3) * (1.0 + heap_unevenness);
}

// Starts a heap where the ground is a and the object b away; false where no heap can reach the point.
bool heapStart(float a, float b, float height, float width, float unevenness)
{
   heap_height_limit = height;
   heap_width_limit = width;
   heap_unevenness = unevenness;
   heap_ground = a * ground_shortening;
   heap_shortening = ground_shortening;
   heap_rise = 0.0;
   if ((height <= 0.0) || (b >= heapReach()))
   {
      heap_share = 0.0;
      return false;
   }
   bool is_near = (a < 2.0 * heapTop());
   heap_share = is_near ? 0.0 : 1.0;  // high above a heap nothing is measured, so the steepest slope counts
   return is_near;
}

// How far to go up from the point to see whether the object sticks out far enough for a full heap.
float heapProbe()
{
   return heap_height_limit / HEAP_SHARE - heap_ground;
}

float heapHash(vec3 cell)
{
   uvec3 v = uvec3(ivec3(cell)) * uvec3(1664525u, 1013904223u, 2654435769u);
   uint h = v.x ^ (v.y >> 7u) ^ (v.z << 3u) ^ v.y ^ v.z;
   h = (h ^ (h >> 15u)) * 2246822519u;
   h = (h ^ (h >> 13u)) * 3266489917u;
   return float((h ^ (h >> 16u)) >> 8u) / 8388607.5 - 1.0;
}

// smooth noise, -1..1
float heapNoise(vec3 p)
{
   vec3 cell = floor(p);
   vec3 f = p - cell;
   f = f * f * (3.0 - 2.0 * f);
   vec4 low;
   vec4 high;
   for (int i = 0; i < 4; i++)
   {
      vec3 corner = cell + vec3(float(i & 1), float(i >> 1), 0.0);
      low[i] = heapHash(corner);
      high[i] = heapHash(corner + vec3(0.0, 0.0, 1.0));
   }
   vec4 level = mix(low, high, f.z);
   return mix(mix(level.x, level.y, f.x), mix(level.z, level.w, f.x), f.y);
}

// Adds the heap around one part: how far the part is from the point, and from the place above it. Over a part that ends
// lower than the probe the second distance is longer by what is missing. The slope is steepest at the part and runs out
// flat; the root of the squares joins neighbouring heaps without a fold.
void heapAdd(vec3 p, float beside, float above)
{
   float full = heap_height_limit / HEAP_SHARE;
   float sticks_out = clamp((full - above + max(beside, 0.0)) / full, 0.0, 1.0);
   vec3 cells = p / max(heap_width_limit, 1e-3);
   float size = sticks_out * (1.0 + heap_unevenness * (0.65 * heapNoise(cells * 1.3) + 0.35 * heapNoise(cells * 3.1 + 17.0)));
   float share = clamp(1.0 - beside / max(heap_width_limit * size, 1e-3), 0.0, 1.0);
   heap_share = max(heap_share, share);
   heap_rise = length(vec2(heap_rise, heap_height_limit * size * share * share));
}

// The distance to the heaped ground, never longer than the true one: the longest of three that are certain. The first is
// how far to go until the ground can have risen to there: it gets steeper towards the object, so that is a quadratic
// equation. The others are the ground less the highest heap, and the way to where heaps end.
float heapedGround(float a, float b)
{
   if (smooth_shapes)
   {
      return a;  // an object that itself holds a heap is measured without it
   }
   float steepest = 2.0 * heap_height_limit / max(heap_width_limit, 1e-3) * (1.0 + heap_unevenness) + HEAP_SHARE;
   float bend = 0.6 * steepest * steepest / max(heap_height_limit, 1e-3);
   float approach = heap_shortening + steepest * heap_share;
   float height = heap_ground - heap_rise;
   float over_heap = 2.0 * height / (approach + sqrt(approach * approach + 4.0 * bend * max(height, 0.0)));
   return max(over_heap, max(a - heapTop(), min(a, b - heapReach())));
}

// How much longer than d, the distance after combining, the height above the ground is now. A heap added later needs it.
float heapShortening(float d)
{
   return (abs(d) > 1e-5) ? max((heap_ground - heap_rise) / d, 1.0) : heap_shortening;
}
