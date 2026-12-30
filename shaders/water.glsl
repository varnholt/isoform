// The water of a scene that has it (PictureLook::water): everything below its level is under water. Follows the light code
// in the generated scene code, which gives waterLevel(), waterWaves(), waterColor() and waterReach(). The water is no part
// of map(), so what lies in it stays visible, selectable and exportable.
//
// Functions:
//   float waterHeight(vec2 at)                 height of the surface with its waves, mm
//   vec3 waterNormal(vec2 at)                  its normal, pointing up
//   float waterHit(ro, rd, t_min, t_max, below)  where a ray that starts below or above the surface meets it, or -1
//   vec3 waterLoss()                           how much light is lost per mm, by colour
//   vec3 waterGlow(ro, rd, dist)               light the water itself sends back along this way through it
//   float waterMirror(float facing, bool below)  the share of light its surface reflects
//   float waterFoam(vec3 p)                    how much foam covers the surface at p, 0..1
//   vec3 waterSun(vec3 p, vec3 to_sun, out vec3 to_light)   the share of sunlight that reaches p under water, with its
//                                              bright lines, and where it comes from down there
//   vec3 waterSunUnderFoam(p, to_sun, out to_light, out foam_at)   the same without the shade of the foam at foam_at
//   void wetten(inout Surface s, vec3 p)       darkens and polishes what is wet

const float WATER_INDEX = 1.333;
const float WATER_TURN = 6.28318531;
const int WATER_WAVE_LAYERS = 9;

// the live view leaves out waves shorter than about twice this (mm), which would only flicker far away
float water_detail = 0.0;

// The surface in units of the wave height, about -1..1, and its slope per mm. Each layer of waves is shorter and lower
// than the one before and gets pushed along by it, which gives sharp crests and wide troughs.
float waterWaveSum(vec2 at, out vec2 slope)
{
   float turn = waterWaves().z;
   float along = WATER_TURN / waterWaves().y;
   vec2 q = at;
   float weight = 1.0;
   float total = 0.0;
   float sum = 0.0;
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
      sum += weight * mix(0.466, wave, shown);
      slope += weight * shown * rise * climb;
      total += weight;
      q -= dir * rise * weight * 0.35 / along;
      weight *= 0.56;
      along *= 1.72;
   }
   slope *= 2.0 / total;
   return 2.0 * (sum / total - 0.466);  // 0.466 is the mean of one wave
}

float waterHeight(vec2 at)
{
   vec2 slope;
   return waterLevel() + waterWaves().x * waterWaveSum(at, slope);
}

vec2 waterSlope(vec2 at)
{
   vec2 slope;
   waterWaveSum(at, slope);
   return waterWaves().x * slope;
}

vec3 waterNormal(vec2 at)
{
   return normalize(vec3(-waterSlope(at), 1.0));
}

bool underWater(vec3 p)
{
   return (p.z < waterLevel() + 1.2 * waterWaves().x) && (p.z < waterHeight(p.xy));
}

float waterHit(vec3 ro, vec3 rd, float t_min, float t_max, bool below)
{
   // only the layer between the lowest trough and the highest crest needs a search
   float reach = 1.2 * waterWaves().x;
   float t = t_min;
   float last = t_max;
   if (abs(rd.z) > 1.0e-6)
   {
      float a = (waterLevel() + reach - ro.z) / rd.z;
      float b = (waterLevel() - reach - ro.z) / rd.z;
      t = max(t, min(a, b));
      last = min(last, max(a, b));
   }
   else if (abs(ro.z - waterLevel()) > reach)
   {
      return -1.0;
   }
   if (t > last)
   {
      return -1.0;
   }
   if (reach <= 1.0e-4)
   {
      return t;
   }
   vec3 p = ro + rd * t;
   float above = p.z - waterHeight(p.xy);
   float side = below ? -1.0 : 1.0;
   bool off_surface = above * side > 0.0;  // a ray that leaves the surface may start a hair on its wrong side
   // the waves are never steeper than about their height over a sixth of their length
   float steep = 14.0 * waterWaves().x / waterWaves().y;
   float pace = 1.0 / (abs(rd.z) + steep * length(rd.xy) + 1.0e-4);
   float before = t;
   for (int i = SURFACE_LOOP_ZERO; i < 96; i++)
   {
      before = t;
      t += max(abs(above) * pace, 2.0e-4 * (reach + t));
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
   // a ray that skims over far waves runs out of steps between their crests
   return (last < t_max) && (t < last) ? t : -1.0;
}

float waterScatter()
{
   return 0.10 / waterReach().x;
}

vec3 waterLoss()
{
   // something white takes on the water's colour after this many mm of it
   return -log(clamp(waterColor(), 0.004, 0.996)) / waterReach().x + waterScatter();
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

// the foam where the nearest solid thing is this far away
float foamOver(vec3 p, float distance_to_scene)
{
   float reach = waterReach().y;
   float gap = max(distance_to_scene, 0.0);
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

float waterFoam(vec3 p)
{
   return (waterReach().y > 0.0) ? foamOver(p, map(p)) : 0.0;
}

vec3 waterSunUnderFoam(vec3 p, vec3 to_sun, out vec3 to_light, out vec3 foam_at)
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
   float e = 0.004 * waterWaves().y + 0.012 * way;  // the sun is a disc, which blurs the lines with depth
   vec2 from = entry;
   vec2 dx = vec2(0.0);
   vec2 dy = vec2(0.0);
   for (int i = SURFACE_LOOP_ZERO; i < 7; i++)
   {
      // three steps back, then the slopes on both sides of that place
      vec2 side = ((i & 1) == 1) ? vec2(e) : vec2(-e);
      vec2 offset = (i < 3) ? vec2(0.0) : ((i < 5) ? vec2(side.x, 0.0) : vec2(0.0, side.y));
      vec2 slope = waterSlope(from + offset);
      from = (i < 3) ? (entry + bend * slope) : from;
      dx += (i == 3) ? slope : ((i == 4) ? -slope : vec2(0.0));
      dy += (i == 5) ? slope : ((i == 6) ? -slope : vec2(0.0));
   }
   dx *= bend / (2.0 * e);
   dy *= bend / (2.0 * e);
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

vec3 waterSun(vec3 p, vec3 to_sun, out vec3 to_light)
{
   vec3 foam_at;
   vec3 sun = waterSunUnderFoam(p, to_sun, to_light, foam_at);
   return sun * waterFoamShade(waterFoam(foam_at));
}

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
