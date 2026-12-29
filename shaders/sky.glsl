// Sky and sun of a scene that has them (PictureLook::sky). Follows the light code in the generated scene code, which gives
// skyToSun(), skySunlight() and skyWeather(); the viewport, path traced pictures and the Shadertoy export all read it.
//
// Functions:
//   vec3 skyLight(vec3 rd)    light of the sky with its clouds, without the sun itself; below the horizon hazy ground
//   vec3 skyDisc(vec3 rd)     light of the sun's disc where rd meets it
//   vec3 skyAmbient(vec3 n)   what the whole sky gives a matte surface facing n (live view)
//
// The colours come from sunlight scattered once in flat layers of air and haze, plus a share for light scattered more
// often. src/core/sky.cpp computes the sunlight that is left at the ground from the same numbers.

const float SKY_SUN = 12.0;  // sunlight above the air
const vec3 SKY_AIR = vec3(0.046, 0.108, 0.265);  // how much the air scatters on the way straight up
const vec3 SKY_OZONE = vec3(0.020, 0.050, 0.002);
const float SUN_RADIUS = 0.00465;  // of the disc, radians
const float SUN_SOLID_ANGLE = 6.793e-5;
const float SKY_PI = 3.14159265;

// how many times more air lies along a direction than straight up (Kasten and Young); up is its sine above the horizon
float skyAirMass(float up)
{
   return 1.0 / (up + 0.15 * pow(degrees(asin(clamp(up, 0.0, 1.0))) + 3.885, -1.253));
}

// the clear sky: up is the sine of the height looked at, toward_sun the cosine of the angle to the sun
vec3 skyClear(float up, float toward_sun)
{
   vec3 weather = skyWeather();
   float haze = 0.01 + 0.4 * weather.y * weather.y;
   vec3 depth = SKY_AIR + haze;
   float seen = skyAirMass(up);
   // light seen low over the horizon was scattered low, where the sun has shone through more air
   float lit = 1.0 / (skyToSun().z + 0.05 + 0.10 * up);
   float air_phase = 3.0 / (16.0 * SKY_PI) * (1.0 + toward_sun * toward_sun);
   const float g = 0.8;
   float haze_phase = (1.0 - g * g) / (4.0 * SKY_PI) / pow(1.0 + g * g - 2.0 * g * toward_sun, 1.5);
   float between = seen - lit;
   between = (abs(between) < 0.01) ? 0.01 : between;
   vec3 once = (SKY_AIR * air_phase + haze * haze_phase) / depth * (seen / between) * exp(-depth * lit) * (1.0 - exp(-depth * between));
   vec3 often = (SKY_AIR + 0.7 * haze) / depth * (0.8 / (4.0 * SKY_PI)) * exp(-0.5 * depth * lit) * (1.0 - exp(-depth * seen));
   return weather.x * SKY_SUN * (once + often) * exp(-SKY_OZONE * lit);
}

vec3 skyLight(vec3 rd)
{
   vec3 to_sun = skyToSun();
   float toward_sun = dot(rd, to_sun);
   float up = max(rd.z, 0.0);
   vec3 color = skyClear(up, toward_sun);
   vec3 overhead = skyClear(0.7, 0.0);
   if (rd.z < 0.0)
   {
      // the ground fades into the haze towards the horizon
      vec3 ground = 0.22 * (skySunlight() * to_sun.z / SKY_PI + overhead);
      return mix(ground, color, exp(60.0 * rd.z));
   }
   float clouds = skyWeather().z;
   if ((clouds <= 0.0) || (up <= 0.0))
   {
      return color;
   }
   // heaped clouds on a sheet overhead, and thin streaks higher up
   vec2 sheet = 1.1 * rd.xy / (up + 0.1);
   vec2 heaps = 1.6 * (sheet + 0.8 * fbm(vec3(sheet * 0.7, 7.0)));
   float cover = 0.72 - 0.42 * clouds;
   float heap = fbm(vec3(heaps, 2.0));
   float density = smoothstep(cover, cover + 0.22, heap);
   float streaks = 0.35 * smoothstep(0.45, 0.85, fbm(vec3(sheet * vec2(0.8, 2.6), 11.0)));
   // a side that thins out towards the sun is lit, the other one lies in the cloud's own shadow
   float lit = clamp(0.62 + 2.2 * (heap - fbm(vec3(heaps + 0.22 * to_sun.xy, 2.0))), 0.25, 1.0);
   float glow = 0.35 + 0.65 * pow(max(toward_sun, 0.0), 8.0);
   vec3 cloud = skySunlight() / SKY_PI * (0.75 * lit + 0.35 * glow * (1.0 - density)) + 0.9 * overhead;
   float amount = 1.0 - (1.0 - density) * (1.0 - streaks);
   amount *= min(4.0 * clouds, 1.0) * smoothstep(0.0, 0.1, up) * exp(-0.05 * skyAirMass(up));
   return mix(color, cloud, amount);
}

vec3 skyDisc(vec3 rd)
{
   vec3 to_sun = skyToSun();
   bool met = (dot(rd, to_sun) > 0.0) && (length(cross(rd, to_sun)) < SUN_RADIUS) && (rd.z > 0.0);
   return met ? (skySunlight() / SUN_SOLID_ANGLE) : vec3(0.0);
}

vec3 skyAmbient(vec3 n)
{
   vec3 to_sun = skyToSun();
   // a mean of the sky overhead and of the lower sky the surface faces
   vec3 side = normalize(vec3(n.xy, 0.0) + vec3(0.0, 0.0, 0.35 + max(n.z, 0.0)));
   vec3 overhead = skyClear(0.7, 0.0);
   vec3 sky = mix(overhead, skyClear(side.z, min(dot(side, to_sun), 0.8)), 0.5);
   vec3 ground = 0.22 * (skySunlight() * to_sun.z / SKY_PI + overhead);
   return mix(ground, sky, clamp(0.5 + 0.5 * n.z, 0.0, 1.0));
}

