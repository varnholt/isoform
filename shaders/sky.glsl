// Sky and sun of a scene that has them (PictureLook::sky). Follows the light code in the generated scene code, which gives
// skyToSun(), skySunlight(), skyWeather(), skyCloudShape() and skyTone(); the viewport, path traced pictures and the Shadertoy export all read it.
//
// Functions:
//   vec3 skyLight(vec3 rd)    light of the sky with its clouds, without the sun itself; below the horizon hazy ground
//   vec3 skyDisc(vec3 rd)     light of the sun's disc where rd meets it
//   vec3 skyAmbient(vec3 n)   what the whole sky gives a matte surface facing n (live view)
//
// The colours come from sunlight scattered once in flat layers of air and haze, plus a share for light scattered more
// often. src/core/sky.cpp computes the sunlight that is left at the ground from the same numbers.

const float SKY_SUN = 8.0;  // sunlight above the air
const vec3 SKY_AIR = vec3(0.046, 0.108, 0.265);  // how much the air scatters on the way straight up
const vec3 SKY_OZONE = vec3(0.020, 0.050, 0.002);
const float SUN_RADIUS = 0.00465;  // of the disc, radians
const float SUN_SOLID_ANGLE = 6.793e-5;
const float SKY_PI = 3.14159265;
const float SKY_BLUE_AIR = 3.5;  // the most air a sky that is blue down to the horizon seems to have
const float CLOUD_VARIATION = 4.7;  // from one cloud pattern to the next one, which shares nothing with it
const float THIN_CLOUD = 0.5;  // how much of the sky behind them stretched clouds hide
const float HORIZON_CLOUDS_END = 0.32;  // sine of the height

// how many times more air lies along a direction than straight up (Kasten and Young); up is its sine above the horizon
float skyAirMass(float up)
{
   return 1.0 / (up + 0.15 * pow(degrees(asin(clamp(up, 0.0, 1.0))) + 3.885, -1.253));
}

// the air that colours the sky at that height: "horizon blue" takes away the long way through it that turns white
float skyAirSeen(float up)
{
   float air = skyAirMass(up);
   return air / (1.0 + skyTone().y * air / SKY_BLUE_AIR);
}

// the clear sky: up is the sine of the height looked at, toward_sun the cosine of the angle to the sun
vec3 skyClear(float up, float toward_sun)
{
   vec3 weather = skyWeather();
   float haze = 0.01 + 0.4 * weather.y * weather.y;
   vec3 depth = SKY_AIR + haze;
   float seen = skyAirSeen(up);
   // light seen low over the horizon was scattered low, where the sun has shone through more air
   float lit = 1.0 / (skyToSun().z + 0.05 + 0.10 * up);
   float air_phase = 3.0 / (16.0 * SKY_PI) * (1.0 + toward_sun * toward_sun);
   const float g = 0.8;
   float haze_phase = (1.0 - g * g) / (4.0 * SKY_PI) / pow(1.0 + g * g - 2.0 * g * toward_sun, 1.5);
   float between = seen - lit;
   between = (abs(between) < 0.01) ? 0.01 : between;
   vec3 once = (SKY_AIR * air_phase + haze * haze_phase) / depth * (seen / between) * exp(-depth * lit) * (1.0 - exp(-depth * between));
   vec3 often = (SKY_AIR + 0.7 * haze) / depth * (0.8 / (4.0 * SKY_PI)) * exp(-0.5 * depth * lit) * (1.0 - exp(-depth * seen));
   vec3 color = weather.x * SKY_SUN * (once + often) * exp(-SKY_OZONE * lit);
   float blue = skyTone().x;
   if (blue > 0.0)
   {
      // deeper: the strongest colour stays, the others give way
      color *= pow(color / max(max(color.r, color.g), max(color.b, 1.0e-6)), vec3(blue));
   }
   return color;
}

vec3 cloudLight(float lit, float density, float toward_sun, vec3 overhead)
{
   float glow = 0.35 + 0.65 * pow(max(toward_sun, 0.0), 8.0);  // thin cloud shines round the sun
   return skySunlight() / SKY_PI * (0.75 * lit + 0.35 * glow * (1.0 - density)) + 0.9 * overhead;
}

#ifdef SKY_HORIZON_CLOUDS
// how thick the clouds far out are, in a direction given by its angle round the horizon and its height
float horizonHeap(float angle, float up)
{
   vec3 shape = skyCloudShape();
   float other = CLOUD_VARIATION * shape.x;
   vec2 p = vec2(9.0 * angle, mix(18.0, 34.0, shape.z) * up);
   return fbm(vec3(p, 5.0 + other)) + 0.35 * fbm(vec3(p * vec2(3.7, 2.65), 8.0 + other));
}

// the bank of clouds low over the horizon: heaps that rise from flat undersides, or flat thin ones when stretched.
// Returns its light and how much it covers.
vec4 horizonCloud(vec2 along, float up, float toward_sun, vec3 overhead)
{
   float stretch = skyCloudShape().z;
   float angle = atan(along.y, along.x);
   float heap = horizonHeap(angle, up);
   float above = horizonHeap(angle, up + 0.014);
   // the angle jumps by a whole turn at one place: pass over to what lies beyond it
   const float JOIN = 0.3;
   float join = smoothstep(SKY_PI - JOIN, SKY_PI, angle);
   if (join > 0.0)
   {
      heap = mix(heap, horizonHeap(angle - 2.0 * SKY_PI, up), join);
      above = mix(above, horizonHeap(angle - 2.0 * SKY_PI, up + 0.014), join);
   }
   // fewer clouds reach higher, so the heaps taper off to their tops
   float edge = mix(0.92, 0.62, skyTone().z) + 0.45 * (1.0 - stretch) * smoothstep(0.04, 0.24, up);
   float density = smoothstep(edge, edge + mix(0.1, 0.2, stretch), heap);
   density *= smoothstep(0.0, 0.012, up) * (1.0 - stretch * smoothstep(0.05, 0.16, up));
   density *= 1.0 - smoothstep(0.24, HORIZON_CLOUDS_END, up);
   // tops of heaps are bright and undersides grey; thin clouds are bright where they are thickest
   float lit = mix(clamp(0.7 + 3.5 * (heap - above), 0.25, 1.1), mix(0.3, 1.0, smoothstep(edge, edge + 0.34, heap)), stretch);
   float amount = density * mix(0.9, THIN_CLOUD, stretch) * exp(-0.05 * skyAirSeen(up));
   return vec4(cloudLight(lit, density, toward_sun, overhead), amount);
}
#endif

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
   vec3 shape = skyCloudShape();
   // seen from above, turned so that long clouds run along x
   mat2 turn = mat2(cos(shape.y), -sin(shape.y), sin(shape.y), cos(shape.y));
   vec2 along = turn * rd.xy;
   vec2 sun_along = turn * to_sun.xy;
   float clouds = skyWeather().z;
   if ((clouds > 0.0) && (up > 0.0))
   {
      // heaped clouds on a sheet overhead, and thin streaks higher up; stretched, the sheet itself becomes long thin bands
      float other = CLOUD_VARIATION * shape.x;
      vec2 sheet = 1.1 * along / (up + mix(0.1, 0.12, shape.z));
      float push = fbm(vec3(sheet * mix(0.7, 0.636, shape.z), 7.0 + other));
      vec2 heaps = mix(vec2(1.6), vec2(0.82, 2.18), shape.z) * (sheet + mix(vec2(0.8), vec2(1.83, 0.69), shape.z) * push);
      float slice = 2.0 + other + 1.5 * shape.z * push;
      float cover = 0.72 - 0.42 * clouds;
      float heap = fbm(vec3(heaps, slice));
      float density = smoothstep(cover, cover + mix(0.22, 0.3, shape.z), heap);
      float streaks = 0.35 * (1.0 - shape.z) * smoothstep(0.45, 0.85, fbm(vec3(sheet * vec2(0.8, 2.6), 11.0 + other)));
      // a side that thins out towards the sun is lit, the other one lies in the cloud's own shadow
      float lit = clamp(0.62 + 2.2 * (heap - fbm(vec3(heaps + 0.22 * sun_along, slice))), 0.25, 1.0);
      float amount = 1.0 - (1.0 - density * mix(1.0, THIN_CLOUD, shape.z)) * (1.0 - streaks);
      amount *= min(4.0 * clouds, 1.0) * smoothstep(0.0, 0.1, up) * exp(-0.05 * skyAirSeen(up));
      color = mix(color, cloudLight(lit, density, toward_sun, overhead), amount);
   }
#ifdef SKY_HORIZON_CLOUDS
   if ((skyTone().z > 0.0) && (up > 0.0) && (up < HORIZON_CLOUDS_END))
   {
      vec4 low = horizonCloud(along, up, toward_sun, overhead);
      color = mix(color, low.rgb, low.a);
   }
#endif
   return color;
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

