// The water of a scene that has it (PictureLook::water): everything below its level is under water. Follows the light code
// in the generated scene code, which gives waterLevel(), waterWaves(), waterColor() and waterReach(). The water is no part
// of map(), so what lies in it stays visible, selectable and exportable.
//
// Functions:
//   void enterWater(vec2 at)                   call where a ray goes in or starts under water: sets the colour by the depth there
//   float waterHeight(vec2 at)                 height of the surface with its waves, mm
//   vec3 waterNormal(vec2 at)                  its normal, pointing up
//   float waterHit(ro, rd, t_min, t_max, below)  where a ray that starts below or above the surface meets it, or -1
//   vec3 waterLoss()                           how much light is lost per mm, by colour
//   vec3 waterGlow(ro, rd, dist)               light the water itself sends back along this way through it
//   float waterMirror(float facing, bool below)  the share of light its surface reflects
//   float waterFoam(vec3 p)                    how much foam covers the surface at p, 0..1
//   vec3 waterSun(vec3 p, vec3 to_sun, out vec3 to_light)   the share of sunlight that reaches p under water, with its
//                                              bright lines, and where it comes from down there
//   void wetten(inout Surface s, vec3 p)       darkens and polishes what is wet

const float WATER_INDEX = 1.333;
const float WATER_TURN = 6.28318531;
const int WATER_WAVE_LAYERS = 9;

#ifdef WATER_BREAKS
const int WATER_STEPS = 200;  // rays that skim along a steep wave need many small ones
#else
const int WATER_STEPS = 96;
#endif

// the live view leaves out waves shorter than about twice this (mm), which would only flicker far away
float water_detail = 0.0;
// how steep the waves it left out are on average
float water_hidden_slope = 0.0;

// The surface in units of the wave height, about -1..1, and its slope per mm. Each layer of waves is shorter and lower
// than the one before and gets pushed along by it, which gives sharp crests and wide troughs.
float waterWaveSum(vec2 at, out vec2 slope)
{
#ifdef WATER_IS_STRETCHED
   vec2 stretch_way = vec2(cos(waterStretch().y), sin(waterStretch().y));
   float squeeze = 1.0 - 1.0 / waterStretch().x;
   at -= stretch_way * dot(at, stretch_way) * squeeze;
#endif
   float turn = waterWaves().z;
   float along = WATER_TURN / waterWaves().y;
   vec2 q = at;
   float weight = 1.0;
   float total = 0.0;
   float sum = 0.0;
   float hidden_sum = 0.0;
   slope = vec2(0.0);
   for (int i = 0; i < WATER_WAVE_LAYERS; i++)
   {
      // golden angle steps inside a fan around the wave direction, wider for the short waves
      float side = fract(0.5 + float(i) * 0.618034) - 0.5;
      float angle = turn + side * min(1.1 + 0.55 * float(i), WATER_TURN);
      vec2 dir = vec2(cos(angle), sin(angle));
      // no crest runs straight for long
      vec2 across = vec2(-dir.y, dir.x);
      float sway = dot(q, across) * along * 0.37 + 1.7 * float(i);
      float x = dot(q, dir) * along + 2.4 * float(i * i) + 1.5 * sin(sway);
      vec2 climb = along * (dir + 0.555 * cos(sway) * across);
      float wave = exp(sin(x) - 1.0);
      float rise = wave * cos(x);
      float shown = 1.0 - smoothstep(0.25, 0.5, water_detail * along / WATER_TURN);
#ifdef WATER_DEEPENS
      float hidden = (1.0 - shown) * weight * along * 0.33;  // 0.33 is the mean slope of one wave
      hidden_sum += hidden * hidden;
#endif
      sum += weight * mix(0.466, wave, shown);
      slope += weight * shown * rise * climb;
      total += weight;
      q -= dir * rise * weight * 0.35 / along;
      weight *= 0.56;
      along *= 1.72;
   }
   slope *= 2.0 / total;
   water_hidden_slope = waterWaves().x * 2.0 / total * sqrt(hidden_sum);
#ifdef WATER_IS_STRETCHED
   slope -= stretch_way * dot(slope, stretch_way) * squeeze;
#endif
   return 2.0 * (sum / total - 0.466);  // 0.466 is the mean of one wave
}

// 0 on the borders between the cells of a net with uneven meshes about 1 wide, larger inside them
float foamCell(vec2 q)
{
   vec2 cell = floor(q);
   float nearest = 8.0;
   float second = 8.0;
   for (int i = 0; i < 9; i++)
   {
      vec2 other = cell + vec2(i % 3 - 1, i / 3 - 1);
      vec2 middle = other + vec2(surfaceHash(vec3(other, 1.0)), surfaceHash(vec3(other, 2.0)));
      float gap = distance(q, middle);
      second = min(second, max(gap, nearest));
      nearest = min(nearest, gap);
   }
   return second - nearest;
}

#ifdef WATER_BREAKS
const float BREAKER_GAP = 0.6;       // between two lines of breaking waves, in distances of the first from the shore
const int SHORE_ROUNDS = 7;           // to find the shore, of three looks at the ground each
const float BREAKER_STEEPNESS = 0.8;  // no part of a breaking wave is steeper

// The shore as seen from shore_from, from where it is taken to run straight. findShore() fills these in.
vec2 shore_from = vec2(0.0);
vec2 shore_away = vec2(0.0);    // unit vector from the shore out onto the water
float shore_distance = 1.0e6;   // of shore_from, mm
float shore_gentleness = 0.0;   // 1 for a beach, 0 for a wall or a rock, where no wave breaks in a line

// Follows the ground's slope to where it comes out of the water. Each round looks at three points around the place it got
// to, closer together near the shore: that skips over stones and ripples, and finds the bank beyond a flat bottom.
#ifdef SHADERTOY_EXPORT
// The renderer asks for the distances: at shorePoint(), as long as findShoreFrom() wants to go on.
struct ShoreSearch
{
   vec2 q;               // where it got to
   vec2 afloat;          // the last place on the water, and how high it stands above the ground
   float afloat_height;
   vec2 uphill;
   float steady;
   float wide;
   float mean;
   vec2 climb;
};

ShoreSearch startShoreSearch(vec2 at)
{
   shore_from = at;
   shore_away = vec2(0.0);
   shore_distance = 1.0e6;
   shore_gentleness = 0.0;
   return ShoreSearch(at, at, -1.0, vec2(0.0), 1.0, 0.3 * waterBreaker().x, 0.0, vec2(0.0));
}

vec2 shoreSide(int i)
{
   float turn = WATER_TURN * float(i % 3) / 3.0;
   return vec2(cos(turn), sin(turn));
}

vec3 shorePoint(ShoreSearch search, int i)
{
   return vec3(search.q + search.wide * shoreSide(i), waterLevel());
}

// takes in the distance at point i and returns whether to go on
bool findShoreFrom(inout ShoreSearch search, int i, float gap)
{
   float first = waterBreaker().x;
   float farthest = first * (1.0 + BREAKER_GAP * waterBreaker().z);
   search.mean += gap / 3.0;
   search.climb -= shoreSide(i) * gap * 2.0 / (3.0 * search.wide);
   if (i % 3 < 2)
   {
      return true;
   }
   float mean = search.mean;
   float steep = length(search.climb);
   if ((mean - search.wide > 1.5 * farthest) || (steep < 0.005))
   {
      return false;
   }
   vec2 way = search.climb / steep;
   search.steady = (i > 2) ? min(search.steady, dot(way, search.uphill)) : search.steady;
   search.uphill = way;
   float step_left = mean / steep;
   if ((mean < 0.0) && (search.afloat_height > 0.0))
   {
      // went too far where the ground rises faster near the shore: back to between the two places
      vec2 back = (search.afloat - search.q) * mean / (mean - search.afloat_height);
      step_left = min(step_left, 0.0);
      search.q += (dot(back, back) < step_left * step_left) ? back : (way * step_left);
   }
   else
   {
      search.afloat = search.q;
      search.afloat_height = mean;
      search.q += way * clamp(step_left, -0.8 * first, 0.8 * first);
   }
   // between a beach and a rock, which both draw it, it turns or is still far off after the last round
   float left = abs(step_left) / first;
   shore_gentleness = (1.0 - smoothstep(0.45, 0.8, steep)) * smoothstep(0.75, 0.95, search.steady) * (1.0 - smoothstep(0.04, 0.12, left));
   bool found = ((left < 0.02) && (i > 3)) || (i == 3 * SHORE_ROUNDS - 1);
   if (!found)
   {
      search.mean = 0.0;
      search.climb = vec2(0.0);
      search.wide = first * clamp(0.4 * left, 0.1, 0.3);
      return true;
   }
   shore_away = -way;
   shore_distance = dot(shore_from - search.q, shore_away);
   if (shore_distance > 1.0)
   {
      shore_distance = distance(shore_from, search.q);
      shore_away = (shore_from - search.q) / shore_distance;
   }
   return false;
}
#else
void findShore(vec2 at)
{
   float first = waterBreaker().x;
   float farthest = first * (1.0 + BREAKER_GAP * waterBreaker().z);
   shore_from = at;
   shore_away = vec2(0.0);
   shore_distance = 1.0e6;
   shore_gentleness = 0.0;
   vec2 q = at;
   vec2 afloat = at;           // the last place on the water, and how high it stands above the ground
   float afloat_height = -1.0;
   vec2 uphill = vec2(0.0);
   float steady = 1.0;
   float wide = 0.3 * first;
   float mean = 0.0;
   vec2 climb = vec2(0.0);
   for (int i = SURFACE_LOOP_ZERO; i < 3 * SHORE_ROUNDS; i++)
   {
      float turn = WATER_TURN * float(i % 3) / 3.0;
      vec2 side = vec2(cos(turn), sin(turn));
      float gap = map(vec3(q + wide * side, waterLevel()));
      mean += gap / 3.0;
      climb -= side * gap * 2.0 / (3.0 * wide);
      if (i % 3 < 2)
      {
         continue;
      }
      float steep = length(climb);
      if ((mean - wide > 1.5 * farthest) || (steep < 0.005))
      {
         return;
      }
      vec2 way = climb / steep;
      steady = (i > 2) ? min(steady, dot(way, uphill)) : steady;
      uphill = way;
      float step_left = mean / steep;
      if ((mean < 0.0) && (afloat_height > 0.0))
      {
         // went too far where the ground rises faster near the shore: back to between the two places
         vec2 back = (afloat - q) * mean / (mean - afloat_height);
         step_left = min(step_left, 0.0);
         q += (dot(back, back) < step_left * step_left) ? back : (way * step_left);
      }
      else
      {
         afloat = q;
         afloat_height = mean;
         q += way * clamp(step_left, -0.8 * first, 0.8 * first);
      }
      // between a beach and a rock, which both draw it, it turns or is still far off after the last round
      float left = abs(step_left) / first;
      shore_gentleness = (1.0 - smoothstep(0.45, 0.8, steep)) * smoothstep(0.75, 0.95, steady) * (1.0 - smoothstep(0.04, 0.12, left));
      if ((left < 0.02) && (i > 3))
      {
         break;
      }
      mean = 0.0;
      climb = vec2(0.0);
      wide = first * clamp(0.4 * left, 0.1, 0.3);
   }
   shore_away = -uphill;
   shore_distance = dot(at - q, shore_away);
   if (shore_distance > 1.0)
   {
      shore_distance = distance(at, q);
      shore_away = (at - q) / shore_distance;
   }
}
#endif

float shoreDistance(vec2 at)
{
   return shore_distance + dot(at - shore_from, shore_away);
}

// the line of breaking waves nearest to a point so far from the shore: 0 is the first
float breakerLine(float away)
{
   return clamp(floor((away / waterBreaker().x - 1.0) / BREAKER_GAP + 0.5), 0.0, waterBreaker().z - 1.0);
}

// how far it is at least to a breaking wave with its foam, mm; 0 or less in the strip where one can be
float breakerClearance(vec2 at)
{
   float first = waterBreaker().x;
   float away = shoreDistance(at);
   float gap = abs(away - first * (1.0 + BREAKER_GAP * breakerLine(away))) - (0.1 * first + 14.0 * waterBreaker().y);
   return (shore_gentleness > 0.0) ? gap : 1.0e6;
}

// how far a breaking wave stands above the other waves, mm, and its foam, 0..1
float waterBreakerRise(vec2 at, out float foam)
{
   foam = 0.0;
   float first = waterBreaker().x;
   float height = waterBreaker().y;
   float away = shoreDistance(at);
   float strength = shore_gentleness * (1.0 - smoothstep(0.6 * first, first, distance(at, shore_from)));
   float line = breakerLine(away);
   if ((strength <= 0.0) || (breakerClearance(at) > 0.0))
   {
      return 0.0;
   }
   // the line wanders and has gaps along the shore
   vec2 foot = (at - shore_away * away) / first;
   float wander = 0.09 * (noise(vec3(foot / 0.28, 2.0 + 7.0 * line)) - 0.5) + 0.02 * (noise(vec3(foot / 0.05, 6.0 + 7.0 * line)) - 0.5);
   float off = away - first * (1.0 + BREAKER_GAP * line + wander);
   float whole = noise(vec3(foot / 0.33, 12.0 + 5.0 * line)) + 1.0 * (noise(vec3(foot / 0.09, 3.0 + 5.0 * line)) - 0.5);
   strength *= smoothstep(0.0, 0.4, whole - mix(-0.4, 0.85, waterStretch().z));
   if (strength <= 0.0)
   {
      return 0.0;
   }
   // steep towards the shore, with a long back towards the sea
   float x = off / height;
   float wide = (x < 0.0) ? 1.8 : 5.0;
   float rise = strength * exp(-x * x / (wide * wide));
   // it tumbles down its front in lumps, further in some places than in others, and leaves torn lace behind
   float lumps = fbm(vec3(at / (1.3 * height), 3.0));
   float spill = 3.0 * noise(vec3(foot * first / (7.0 * height), 9.0));
   float front = 1.0 - smoothstep(0.0, 1.0, max(-0.6 - spill - x, x - 0.5) + 4.0 * (lumps - 0.45));
   float torn = fbm(vec3(foot * first / (9.0 * height), x / 6.0));
   float lace = 1.0 - smoothstep(0.10, 0.24, foamCell(at / (2.2 * height) + 1.5 * lumps));
   lace *= smoothstep(0.42, 0.62, torn) * (1.0 - smoothstep((x < 0.0) ? 2.5 : 5.0, (x < 0.0) ? 6.0 : 13.0, abs(x)));
   // thin and see-through where the wave is low
   float cover = mix(0.35, 1.0, smoothstep(0.25, 0.9, strength)) * mix(0.6, 1.0, smoothstep(0.35, 0.6, lumps));
   foam = clamp(max(front * cover, 0.75 * lace), 0.0, 1.0) * smoothstep(0.05, 0.4, strength);
   return height * (rise + 0.2 * front * strength * (lumps - 0.5));
}
#endif

// Foam lets light through from all sides, so a breaking wave's front is never as dark as something solid would be.
vec3 waterFoamNormal(vec3 n)
{
#ifdef WATER_BREAKS
   return normalize(n + vec3(0.0, 0.0, 1.0));
#else
   return n;
#endif
}

// how far the surface can stand above its level, mm
float waterTop()
{
#ifdef WATER_BREAKS
   return 1.2 * waterWaves().x + 1.1 * waterBreaker().y;
#else
   return 1.2 * waterWaves().x;
#endif
}

float waterHeight(vec2 at)
{
   vec2 slope;
   float height = waterLevel() + waterWaves().x * waterWaveSum(at, slope);
#ifdef WATER_BREAKS
   float foam;
   height += waterBreakerRise(at, foam);
#endif
   return height;
}

vec2 waterSlope(vec2 at)
{
   vec2 slope;
   waterWaveSum(at, slope);
   slope *= waterWaves().x;
#ifdef WATER_BREAKS
   float foam;
   float e = max(0.1 * waterBreaker().y, 0.5 * water_detail);
#ifdef SHADERTOY_EXPORT
   float rise = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 3; i++)
   {
      vec2 aside = (i == 0) ? vec2(0.0) : ((i == 1) ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
      float there = waterBreakerRise(at + e * aside, foam);
      rise = (i == 0) ? there : rise;
      slope += aside * (there - rise) / e;
   }
#else
   float rise = waterBreakerRise(at, foam);
   slope += vec2(waterBreakerRise(at + vec2(e, 0.0), foam) - rise, waterBreakerRise(at + vec2(0.0, e), foam) - rise) / e;
#endif
#endif
   return slope;
}

vec3 waterNormal(vec2 at)
{
   return normalize(vec3(-waterSlope(at), 1.0));
}

// Seen flat, waves show the sides that face the eye. Without this, far waves too small to draw would leave a pale mirror
// where the deep colour belongs.
vec3 waterFacingNormal(vec3 n, vec3 rd)
{
#ifdef WATER_DEEPENS
   vec2 away = rd.xy / max(length(rd.xy), 1.0e-4);
   return normalize(vec3(n.xy - away * water_hidden_slope * n.z, n.z));
#else
   return n;
#endif
}

bool underWater(vec3 p)
{
   return (p.z < waterLevel() + waterTop()) && (p.z < waterHeight(p.xy));
}

#ifdef SHADERTOY_EXPORT
#ifdef WATER_BREAKS
// where a ray from above comes to the layer of the waves, at half the height of a breaking wave: from there the shore is
// looked for, once for the whole way through this layer and before waterHit()
vec2 shoreSearchStart(vec3 ro, vec3 rd, float t_max)
{
   vec3 heights = waterLevel() + vec3(waterTop(), -1.2 * waterWaves().x, 0.5 * waterBreaker().y);
   vec3 t = (abs(rd.z) > 1.0e-6) ? ((heights - ro.z) / rd.z) : vec3(0.0, t_max, 0.0);
   float first = max(min(t.x, t.y), 0.0);
   float last = max(min(max(t.x, t.y), t_max), first);
   return ro.xy + rd.xy * clamp(t.z, first, last);
}
#endif

#endif
float waterHit(vec3 ro, vec3 rd, float t_min, float t_max, bool below)
{
   // only the layer between the lowest trough and the highest crest needs a search
   float reach = 1.2 * waterWaves().x;
   float top = waterTop();
   float t = t_min;
   float last = t_max;
   if (abs(rd.z) > 1.0e-6)
   {
      float a = (waterLevel() + top - ro.z) / rd.z;
      float b = (waterLevel() - reach - ro.z) / rd.z;
      t = max(t, min(a, b));
      last = min(last, max(a, b));
   }
   else if ((ro.z > waterLevel() + top) || (ro.z < waterLevel() - reach))
   {
      return -1.0;
   }
   if (t > last)
   {
      return -1.0;
   }
   if (top <= 1.0e-4)
   {
      return t;
   }
#ifndef SHADERTOY_EXPORT
#ifdef WATER_BREAKS
   // asked once for the whole way through this layer, at half the height of a breaking wave
   float t_crest = (abs(rd.z) > 1.0e-6) ? ((waterLevel() + 0.5 * waterBreaker().y - ro.z) / rd.z) : t;
   findShore(ro.xy + rd.xy * clamp(t_crest, t, last));
#endif
#endif
#ifdef SHADERTOY_EXPORT
   float side = below ? -1.0 : 1.0;
   // the waves are never steeper than about their height over a sixth of their length
   float steep = 14.0 * waterWaves().x / waterWaves().y;
   float pace = 1.0 / (abs(rd.z) + steep * length(rd.xy) + 1.0e-4);
#ifdef WATER_BREAKS
   float slow_pace = 1.0 / (abs(rd.z) + (steep + BREAKER_STEEPNESS) * length(rd.xy) + 1.0e-4);
#endif
   // one loop for the way to the surface and, once that is crossed, for halving the last step
   const int halvings = 8;
   bool off_surface = false;  // a ray that leaves the surface may start a hair on its wrong side
   bool crossed = false;
   int halved = 0;
   float before = t;
   for (int i = SURFACE_LOOP_ZERO; i <= WATER_STEPS + halvings; i++)
   {
      float here = crossed ? (0.5 * (before + t)) : t;
      vec3 p = ro + rd * here;
      float above = p.z - waterHeight(p.xy);
      bool is_off = above * side > 0.0;
      if (crossed)
      {
         before = is_off ? here : before;
         t = is_off ? t : here;
         halved++;
         if (halved == halvings)
         {
            return t;
         }
         continue;
      }
      off_surface = off_surface || is_off;
      crossed = off_surface && !is_off;
      if (crossed)
      {
         continue;
      }
      if (((i > 0) && (t >= last)) || (i >= WATER_STEPS))
      {
         break;
      }
      before = t;
      float onward = abs(above) * pace;
#ifdef WATER_BREAKS
      onward = max(abs(above) * slow_pace, min(onward, breakerClearance(p.xy)));
#endif
      t = min(t + max(onward, 2.0e-4 * (top + t)), last);
   }
#else
   vec3 p = ro + rd * t;
   float above = p.z - waterHeight(p.xy);
   float side = below ? -1.0 : 1.0;
   bool off_surface = above * side > 0.0;  // a ray that leaves the surface may start a hair on its wrong side
   // the waves are never steeper than about their height over a sixth of their length
   float steep = 14.0 * waterWaves().x / waterWaves().y;
   float pace = 1.0 / (abs(rd.z) + steep * length(rd.xy) + 1.0e-4);
#ifdef WATER_BREAKS
   float slow_pace = 1.0 / (abs(rd.z) + (steep + BREAKER_STEEPNESS) * length(rd.xy) + 1.0e-4);
#endif
   float before = t;
   for (int i = SURFACE_LOOP_ZERO; i < WATER_STEPS; i++)
   {
      before = t;
      float onward = abs(above) * pace;
#ifdef WATER_BREAKS
      onward = max(abs(above) * slow_pace, min(onward, breakerClearance(p.xy)));
#endif
      t += max(onward, 2.0e-4 * (top + t));
      if (t >= last)
      {
         t = last;
      }
      p = ro + rd * t;
      above = p.z - waterHeight(p.xy);
      if (above * side > 0.0)
      {
         off_surface = true;
      }
      else if (off_surface)
      {
         // between the last two steps
         for (int k = SURFACE_LOOP_ZERO; k < 8; k++)
         {
            float middle = 0.5 * (before + t);
            p = ro + rd * middle;
            if ((p.z - waterHeight(p.xy)) * side > 0.0)
            {
               before = middle;
            }
            else
            {
               t = middle;
            }
         }
         return t;
      }
      if (t >= last)
      {
         break;
      }
   }
#endif
   // a ray that skims over far waves runs out of steps between their crests
   return (last < t_max) && (t < last) ? t : -1.0;
}

float waterScatter()
{
   return 0.10 / waterReach().x;
}

float water_deepness = 0.0;  // 0 where the shallow colour holds, 1 where the deep one does

#ifdef SHADERTOY_EXPORT
#ifdef WATER_DEEPENS
// Straight down to the ground: takes in the distance at this depth, moves on and returns whether to look again. The least
// step keeps it going beside a wall. This sets the colour by the depth.
bool deepen(inout float depth, float gap)
{
   float full = waterDeepDepth();
   bool on_ground = gap <= 0.01 * full;
   depth += on_ground ? min(gap, 0.0) : max(gap, 0.12 * full);
   water_deepness = smoothstep(0.15, 1.0, depth / full);
   return !on_ground && (depth < full);
}
#endif
#else
void enterWater(vec2 at)
{
#ifdef WATER_DEEPENS
   // Straight down to the ground. The least step keeps it going beside a wall.
   float full = waterDeepDepth();
   float depth = 0.0;
   for (int i = SURFACE_LOOP_ZERO; (i < 10) && (depth < full); i++)
   {
      float gap = map(vec3(at, waterLevel() - depth));
      depth += (gap > 0.01 * full) ? max(gap, 0.12 * full) : min(gap, 0.0);
      if (gap <= 0.01 * full)
      {
         break;
      }
   }
   water_deepness = smoothstep(0.15, 1.0, depth / full);
#endif
}
#endif

vec3 waterLoss()
{
   vec3 color = waterColor();
#ifdef WATER_DEEPENS
   color = mix(color, waterDeepColor(), water_deepness);
#endif
   // something white takes on the water's colour after this many mm of it
   return -log(clamp(color, 0.004, 0.996)) / waterReach().x + waterScatter();
}

// what a white, matte surface facing up shows of the sky alone
vec3 waterSkylight()
{
#ifdef SCENE_HAS_SKY
   return skyAmbient(vec3(0.0, 0.0, 1.0));
#else
   return vec3(0.35);
#endif
}

// what the same surface shows of all daylight
vec3 waterDaylight()
{
#ifdef SCENE_HAS_SKY
   return skySunlight() * skyToSun().z / SKY_PI + waterSkylight();
#else
   return waterSkylight();
#endif
}

vec3 waterGlow(vec3 ro, vec3 rd, float dist)
{
   vec3 loss = waterLoss();
   vec3 deep = 0.66 * waterScatter() / loss;  // endless water seen from straight above gives back half of this
   float depth = max(waterLevel() - ro.z, 0.0);
   float deeper = max(1.0 - rd.z, 0.001);  // daylight fades on its way down, and again on its way to the eye
   return waterDaylight() * deep * exp(-loss * depth) * (1.0 - exp(-loss * deeper * dist)) / deeper;
}

// how a surface under water sees a lamp in this direction
vec3 waterDimming(vec3 p, vec3 to_light, float reach)
{
   float way = (to_light.z > 0.0) ? ((waterHeight(p.xy) - p.z) / to_light.z) : reach;
   return exp(-waterLoss() * clamp(way, 0.0, reach));
}

float waterMirror(float facing, bool below)
{
   float index = below ? (1.0 / WATER_INDEX) : WATER_INDEX;
   float inside = 1.0 - (1.0 - facing * facing) / (index * index);
   if (inside <= 0.0)
   {
      return 1.0;  // from below, a flat view of the surface shows only a mirror
   }
   float onward = sqrt(inside);
   float across = (facing - index * onward) / (facing + index * onward);
   float upright = (index * facing - onward) / (index * facing + onward);
   return 0.5 * (across * across + upright * upright);
}

// foam round whatever the water touches
#ifdef SHADERTOY_EXPORT
// distance is that of the scene from p
float waterEdgeFoam(vec3 p, float distance)
{
   float reach = waterReach().y;
   float gap = max(distance, 0.0);
#else
float waterEdgeFoam(vec3 p)
{
   float reach = waterReach().y;
   if (reach <= 0.0)
   {
      return 0.0;
   }
   float gap = max(map(p), 0.0);
#endif
   if (gap >= reach)
   {
      return 0.0;
   }
   float near = 1.0 - gap / reach;
   // thinner in some places than in others
   near += 0.9 * (fbm(vec3(p.xy / (5.0 * reach), 0.37)) - 0.55) * (1.0 - near);
   vec2 q = p.xy / (1.5 * reach);
   q += 0.55 * vec2(noise(vec3(1.9 * q, 3.0)), noise(vec3(1.9 * q, 8.0)));
   // threads round open cells, closing up into a white rim where the water ends
   float width = clamp(near, 0.0, 1.0);
   width *= width;
   float lace = 1.0 - smoothstep(0.25 * width, 0.55 * width + 0.02, foamCell(q));
   lace = max(lace, 0.8 * (1.0 - smoothstep(0.2 * width, 0.6 * width + 0.02, foamCell(3.1 * q + 5.0))));
   lace *= smoothstep(0.05, 0.35, near);
   return clamp(max(lace, smoothstep(0.86, 0.97, near)), 0.0, 1.0);
}

#ifdef SHADERTOY_EXPORT
float waterFoam(vec3 p, float distance)
{
   float foam = waterEdgeFoam(p, distance);
#else
float waterFoam(vec3 p)
{
   float foam = waterEdgeFoam(p);
#endif
#ifdef WATER_BREAKS
   float breaking;
   waterBreakerRise(p.xy, breaking);
   foam = max(foam, breaking);
#endif
   return foam;
}

#ifdef SHADERTOY_EXPORT
// the same at this depth, without the shade of the foam, which is at foam_at
vec3 waterSunUnderFoam(vec3 p, float depth, vec3 to_sun, out vec3 to_light, out vec3 foam_at)
{
   // the sun's rays stand steeper under water
   to_light = vec3(to_sun.xy / WATER_INDEX, 0.0);
   to_light.z = sqrt(1.0 - dot(to_light.xy, to_light.xy));
   float way = depth / to_light.z;
   vec2 entry = p.xy + to_light.xy * way;
   // Waves bend the rays aside by their slope. Follow them back to where the light that arrives here came in, then see
   // how much the waves squeeze or spread it there: that draws the bright lines on the ground.
   float bend = way * (1.0 - 1.0 / WATER_INDEX);
   vec2 from = entry;
   float e = 0.004 * waterWaves().y + 0.012 * way;  // the sun is a disc, which blurs the lines with depth
   vec2 dx = vec2(0.0);
   vec2 dy = vec2(0.0);
   const int rounds = 3;
   for (int i = SURFACE_LOOP_ZERO; i < rounds + 4; i++)
   {
      int side = i - rounds;  // then the slopes on four sides of that place
      vec2 aside = ((side & 1) == 0) ? vec2(e, 0.0) : vec2(0.0, e);
      vec2 step_aside = (side < 0) ? vec2(0.0) : ((side < 2) ? aside : -aside);
      vec2 slope = waterSlope(from + step_aside);
      if (side < 0)
      {
         from = entry + bend * slope;
      }
      else
      {
         slope *= ((side < 2) ? bend : -bend) / (2.0 * e);
         dx += ((side & 1) == 0) ? slope : vec2(0.0);
         dy += ((side & 1) == 0) ? vec2(0.0) : slope;
      }
   }
   float squeeze = abs((1.0 - dx.x) * (1.0 - dy.y) - dx.y * dy.x);
   float focus = min(1.0 / max(squeeze, 0.05), 5.0);
   float spread = to_sun.z / to_light.z;  // a low sun's light is spread over more of the surface
   foam_at = vec3(from, waterLevel());
   return exp(-waterLoss() * way) * (1.0 - waterMirror(to_sun.z, false)) * spread * focus;
}

// the share of light that foam at this place leaves for the ground below it
float waterFoamShade(float foam)
{
   return 1.0 - 0.8 * foam;
}
#else
vec3 waterSun(vec3 p, vec3 to_sun, out vec3 to_light)
{
   // the sun's rays stand steeper under water
   to_light = vec3(to_sun.xy / WATER_INDEX, 0.0);
   to_light.z = sqrt(1.0 - dot(to_light.xy, to_light.xy));
   float depth = max(waterHeight(p.xy) - p.z, 0.0);
   float way = depth / to_light.z;
   vec2 entry = p.xy + to_light.xy * way;
   // Waves bend the rays aside by their slope. Follow them back to where the light that arrives here came in, then see
   // how much the waves squeeze or spread it there: that draws the bright lines on the ground.
   float bend = way * (1.0 - 1.0 / WATER_INDEX);
   vec2 from = entry;
   for (int i = 0; i < 3; i++)
   {
      from = entry + bend * waterSlope(from);
   }
   float e = 0.004 * waterWaves().y + 0.012 * way;  // the sun is a disc, which blurs the lines with depth
   vec2 dx = (waterSlope(from + vec2(e, 0.0)) - waterSlope(from - vec2(e, 0.0))) * (bend / (2.0 * e));
   vec2 dy = (waterSlope(from + vec2(0.0, e)) - waterSlope(from - vec2(0.0, e))) * (bend / (2.0 * e));
   float squeeze = abs((1.0 - dx.x) * (1.0 - dy.y) - dx.y * dy.x);
   float focus = min(1.0 / max(squeeze, 0.05), 5.0);
   float spread = to_sun.z / to_light.z;  // a low sun's light is spread over more of the surface
   float open = 1.0 - 0.8 * waterFoam(vec3(from, waterLevel()));  // foam shades the ground
   return exp(-waterLoss() * way) * (1.0 - waterMirror(to_sun.z, false)) * spread * focus * open;
}
#endif

#ifdef SHADERTOY_EXPORT
// under tells whether p is under water
void wetten(inout Surface s, vec3 p, bool under)
{
   float splash = waterReach().z;
   float above = p.z - waterLevel();
   if (above > waterWaves().x + 1.3 * splash)
   {
      return;
   }
   // the edge of the wet part wanders
   float edge = waterWaves().x + splash * (0.7 + 0.6 * (fbm(p / max(3.0 * splash, 1.0e-3)) - 0.5));
   float wet = (splash > 0.0) ? (1.0 - smoothstep(0.55 * edge, max(edge, 1.0e-3), above)) : float(under);
   // water fills the pores of rough, matte things: they turn darker and deeper in colour
   float pores = smoothstep(0.25, 0.7, s.roughness) * (1.0 - s.metallic) * (1.0 - s.transmission);
   vec3 soaked = s.color * mix(vec3(0.30), vec3(0.62), s.color);
   s.color = mix(s.color, soaked, wet * pores);
   // above the water a film of it shines; below there is no film to shine
   float film = wet * smoothstep(-0.5, 0.5, above / max(waterWaves().x, 0.5)) * float(!under);
   s.roughness = mix(s.roughness, min(s.roughness, 0.16), film);
}
#else
void wetten(inout Surface s, vec3 p)
{
   float splash = waterReach().z;
   float above = p.z - waterLevel();
   if (above > waterWaves().x + 1.3 * splash)
   {
      return;
   }
   // the edge of the wet part wanders
   float edge = waterWaves().x + splash * (0.7 + 0.6 * (fbm(p / max(3.0 * splash, 1.0e-3)) - 0.5));
   float wet = (splash > 0.0) ? (1.0 - smoothstep(0.55 * edge, max(edge, 1.0e-3), above)) : float(underWater(p));
   // water fills the pores of rough, matte things: they turn darker and deeper in colour
   float pores = smoothstep(0.25, 0.7, s.roughness) * (1.0 - s.metallic) * (1.0 - s.transmission);
   vec3 soaked = s.color * mix(vec3(0.30), vec3(0.62), s.color);
   s.color = mix(s.color, soaked, wet * pores);
   // above the water a film of it shines; below there is no film to shine
   float film = wet * smoothstep(-0.5, 0.5, above / max(waterWaves().x, 0.5)) * float(!underWater(p));
   s.roughness = mix(s.roughness, min(s.roughness, 0.16), film);
}
#endif
