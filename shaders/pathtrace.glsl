// High quality pictures: follows light through the scene, bounce by bounce, one random path per pixel and pass. The
// passes are added up as linear light and averaged by the caller, so the grain fades the more passes are drawn.
// Follows the generated scene code, bakeddistance.glsl and shading.glsl. Needs a #version line in front.
//
// Glowing surfaces light the scene like lamps when a path meets them; the scene's own lights are asked directly at
// every bounce. A scene with a sky is lit by it, and its sun is asked at every bounce as well. Without any of them, the
// backdrop and its soft boxes light the scene.

layout(location = 0) out vec4 out_light;  // rgb: linear light, a: 1 for a counted path

uniform mat4 u_inverse_view_projection;
uniform vec2 u_resolution;
uniform int u_pass;
uniform int u_bounces;
uniform float u_exposure;
uniform vec4 u_haze;  // rgb: colour of the air, a: how much of it lies in one millimetre
uniform float u_vignette;  // how much darker the picture's corners get
uniform int u_resolve;  // 1: turns the light added up so far into the picture's colours instead of tracing
layout(binding = 0) uniform sampler2D u_light;
uniform float u_firefly_limit;  // a single path is never brighter than this, which removes stray bright dots

uniform vec3 u_eye;
uniform vec2 u_lens;  // x: radius of the opening, y: distance that is in focus, millimetres; radius 0 keeps all sharp

const int MAX_PANES = 4;  // glass does not count as a bounce until this many
#ifdef SCENE_HAS_WATER
const float WATER_ROUGHNESS = 0.05;  // ripples too small to be drawn
#endif
const float SHARP = 0.25;  // below this roughness only chance finds the lamps' small reflections
const int MAX_FLARES = 8;
uniform int u_flare_count;
uniform vec4 u_flares[2 * MAX_FLARES];  // place in the picture (-1..1 up, x in the same unit), then colour and strength

const float PI_PATH = 3.14159265;

// what a path meets outside the scene: the picture's backdrop when seen straight on or through glass, afterwards the
// studio with its soft boxes, which lights scenes without lamps of their own
vec3 surroundings(vec3 rd, bool seen_directly)
{
#ifdef SCENE_HAS_SKY
   return skyLight(rd);  // sunLight() and sunMet() add the sun
#endif
   return seen_directly ? background(rd) : (studioEnvironment(rd, 0.0) * ambientLight());
}

uint random_state;

// The smallest detail worth finding, millimetres: about a tenth of a pixel at the first surface the path meets. The live
// view looks far closer than that, which costs most of the time on large scenes and shows nothing more.
float path_detail = 0.001;

#ifdef SCENE_HAS_SKY
const int PATH_MAX_STEPS = 480;  // outdoors rays skim far over ground and water before they reach the sky
#else
const int PATH_MAX_STEPS = 160;
#endif
const float PATH_DETAIL_FRACTION = 0.0001;     // of the distance to the first surface
const float PATH_TOLERANCE_FRACTION = 0.0006;  // of the distance travelled since the last surface

float pathMarch(vec3 ro, vec3 rd, float t_min, float t_max)
{
   float t = t_min;
   float d = 0.0;
   for (int i = SHADING_ZERO; i < PATH_MAX_STEPS; i++)
   {
      d = marchDistance(ro + rd * t);
      if (d < path_detail + PATH_TOLERANCE_FRACTION * t)
      {
         return t;
      }
      t += d * 0.9;
      if (t > t_max)
      {
         return -1.0;
      }
   }
#ifdef SCENE_HAS_SKY
   // still well clear of everything: it goes on into the sky
   if (d > 10.0 * (path_detail + PATH_TOLERANCE_FRACTION * t))
   {
      return -1.0;
   }
#endif
   // a ray that grazes a surface runs out of steps close to it
   return t;
}

vec3 pathNormal(vec3 p)
{
   float e = 3.0 * path_detail;
   vec3 n = vec3(0.0);
   for (int i = SHADING_ZERO; i < 4; i++)
   {
      vec3 k = 2.0 * vec3(((i + 3) >> 1) & 1, (i >> 1) & 1, i & 1) - 1.0;
      n += k * map(p + k * e);
   }
   return normalize(n);
}

// PCG hash, a new well-mixed number per call
float random()
{
   random_state = random_state * 747796405u + 2891336453u;
   uint word = ((random_state >> ((random_state >> 28u) + 4u)) ^ random_state) * 277803737u;
   return float((word >> 22u) ^ word) * (1.0 / 4294967296.0);
}

void seedRandom(uvec2 pixel, uint pass)
{
   random_state = pixel.x + pixel.y * 65536u;
   random();
   random_state += pass * 2654435769u;
   random();
}

// Far away a ray stops centimetres before the surface, where masked material layers no longer count (layer_reach_mm in
// scenecodelooks.cpp), so the look is taken from the surface itself.
Surface surfaceAt(vec3 p, vec3 n)
{
#ifdef SCENE_HAS_WATER
   p -= n * map(p);
   Surface surface = mapSurface(p);
   wetten(surface, p);
   return surface;
#else
   return mapSurface(p - n * map(p));
#endif
}

#ifdef SCENE_HAS_WATER
// the water's own surface: foam, or clear water, which bends the light that goes through
Surface waterSurface(vec3 p, out bool clear)
{
   surface_bump = vec3(0.0);
   clear = random() >= waterFoam(p);
   return clear ? Surface(0.0, vec3(1.0), WATER_ROUGHNESS, 0.0, vec3(0.0), 1.0, -1.0)
                : Surface(0.0, vec3(0.88), 0.9, 0.0, vec3(0.0), 0.0, -1.0);
}
#endif

mat3 basisAround(vec3 n)
{
   vec3 side = normalize((abs(n.z) < 0.9) ? cross(n, vec3(0.0, 0.0, 1.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
   return mat3(side, cross(n, side), n);
}

vec3 diffuseDirection(vec3 n)
{
   float radius = sqrt(random());
   float angle = 2.0 * PI_PATH * random();
   return basisAround(n) * vec3(radius * cos(angle), radius * sin(angle), sqrt(max(1.0 - radius * radius, 0.0)));
}

// the half vector of a GGX surface, drawn by how often the microscopic facets face that way
vec3 facetNormal(vec3 n, float roughness)
{
   float alpha = max(roughness * roughness, 0.0005);
   float u = random();
   float angle = 2.0 * PI_PATH * random();
   float cos_theta = sqrt((1.0 - u) / (1.0 + (alpha * alpha - 1.0) * u));
   float sin_theta = sqrt(max(1.0 - cos_theta * cos_theta, 0.0));
   return basisAround(n) * vec3(sin_theta * cos(angle), sin_theta * sin(angle), cos_theta);
}

// how likely facetNormal() sends a path in a direction, per solid angle
float facetChance(float ndh, float vdh, float alpha)
{
   return ggxDistribution(ndh, alpha) * max(ndh, 0.0) / (4.0 * vdh);
}

// light of the scene's lamps on a matte surface, each asked with a shadow ray
vec3 lampLight(vec3 p, vec3 n, float start)
{
   vec3 light = vec3(0.0);
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
#ifdef SCENE_HAS_SKY
      if (i == SCENE_SUN)
      {
         continue;  // see sunLight()
      }
#endif
      SceneLight lamp = sceneLight(i);
      vec3 to_light;
      float attenuation;
      sampleLight(lamp, p, to_light, attenuation);
      // a soft lamp is spread out: each path looks at another point of it
      to_light = normalize(to_light + lamp.softness * 0.1 * diffuseDirection(to_light));
      float facing = dot(n, to_light);
      if ((facing <= 0.0) || (attenuation <= 0.0))
      {
         continue;
      }
      float reach = (lamp.type == 0) ? 1.0e6 : length(lamp.position - p);
      if (!lamp.cast_shadows || (pathMarch(p, to_light, start, reach) < 0.0))
      {
         vec3 found = lamp.color * lamp.intensity * attenuation * facing;
#ifdef SCENE_HAS_WATER
         found *= underWater(p + n * start) ? waterDimming(p, to_light, reach) : vec3(1.0);
#endif
         light += found;
      }
   }
   return light;
}

#ifdef SCENE_HAS_LAMPS
// light of one random point on a glowing shape: what arrives at p per solid angle, times the solid angle it stands for
vec3 glowLight(vec3 p, vec3 n, float start, out vec3 to_lamp, out float solid_angle)
{
   vec3 point;
   vec3 lamp_normal;
   float area;
   sceneLamp(p, vec4(random(), random(), random(), random()), random(), point, lamp_normal, area);
   to_lamp = point - p;
   float distance = length(to_lamp);
   to_lamp /= distance;
   solid_angle = area * max(-dot(lamp_normal, to_lamp), 0.0) / (distance * distance);
   if ((solid_angle <= 0.0) || (dot(n, to_lamp) <= 0.0))
   {
      return vec3(0.0);
   }
   float t = pathMarch(p, to_lamp, start, distance + 5.0);
   if ((t < 0.0) || (t < distance - 20.0 - 0.002 * distance))
   {
      return vec3(0.0);
   }
   surface_normal = lamp_normal;
   return surfaceAt(p + to_lamp * t, lamp_normal).emission * solid_angle;
}
#endif

#ifdef SCENE_HAS_SKY
const float SCATTERED_SUN = 4.0;  // the brightest glint seen by way of a matte surface, or it leaves dots
const float BRIGHTEST_GLINT = 60.0;  // of the sun itself and its mirror images, which are found reliably
vec3 sun_seen = vec3(0.0);  // their light, kept apart because u_firefly_limit would dim it

// adds sunlight a path found; most is the limit after a matte surface, 0 before one
void addSun(inout vec3 light, vec3 found, float most)
{
   if (most > 0.0)
   {
      light += min(found, vec3(most));
      return;
   }
   sun_seen += found;
}

// the power heuristic: how much one way of finding the light counts beside the other
float countedShare(float chance, float other)
{
   return chance * chance / max(chance * chance + other * other, 1.0e-20);
}

vec3 sun_through = vec3(1.0);  // what is left of the sun's light where sunFacing() was asked last: less under water

// how squarely the sun shines on a surface, 0 in shadow; to_light is the point of its small disc this path looks at
float sunFacing(vec3 p, vec3 n, float start, out vec3 to_light)
{
   vec3 to_sun = skyToSun();
   float radius = SUN_RADIUS * sqrt(random());
   float angle = 2.0 * PI_PATH * random();
   to_light = normalize(to_sun + basisAround(to_sun) * vec3(radius * cos(angle), radius * sin(angle), 0.0));
   sun_through = vec3(1.0);
#ifdef SCENE_HAS_WATER
   if (underWater(p + n * start))  // foam lies on the surface, not under it
   {
      vec3 in_air = to_light;
      sun_through = waterSun(p, in_air, to_light);
      float bent = dot(n, to_light);
      if (bent <= 0.0)
      {
         return 0.0;
      }
      float way = max(waterHit(p, to_light, start, 1.0e6, true), 0.0);
      bool open = (pathMarch(p, to_light, start, max(way, start)) < 0.0) && (pathMarch(p + to_light * way, in_air, start, 1.0e6) < 0.0);
      return open ? bent : 0.0;
   }
#endif
   float facing = dot(n, to_light);
   bool lit = (facing > 0.0) && (to_light.z > 0.0) && (pathMarch(p, to_light, start, 1.0e6) < 0.0);
   return lit ? facing : 0.0;
}

// what a surface sends on along rd of the sunlight falling on it: matte light and the sun's glint
vec3 sunLight(vec3 p, vec3 n, vec3 rd, Surface surface, vec3 f0, float alpha, float start)
{
   vec3 to_light;
   float facing = sunFacing(p, n, start, to_light);
   if (facing <= 0.0)
   {
      return vec3(0.0);
   }
   vec3 half_way = normalize(to_light - rd);
   float seen = max(dot(-rd, half_way), 0.001);
   float chance = facetChance(dot(n, half_way), seen, alpha);
   vec3 whole_coat = fresnelSchlick(max(dot(-rd, n), 0.0), f0);
   vec3 matte = (1.0 - whole_coat) * (1.0 - surface.metallic) * (1.0 - surface.transmission) * surface.color * facing / PI_PATH;
   vec3 glint = fresnelSchlick(seen, f0) * chance * countedShare(1.0 / SUN_SOLID_ANGLE, chance);
   return skySunlight() * sun_through * (matte + glint);
}

// the sun met by chance: chance is how likely the last bounce took this direction, -1 when nothing asked for the sun yet
vec3 sunMet(vec3 rd, float chance)
{
   return skyDisc(rd) * ((chance < 0.0) ? 1.0 : countedShare(chance, 1.0 / SUN_SOLID_ANGLE));
}
#endif

vec3 followPath(vec3 ro, vec3 rd, float t_max)
{
   vec3 light = vec3(0.0);
   vec3 share = vec3(1.0);  // how much of what is found next reaches the eye
   float t_min = 0.0;
   bool seen_directly = true;
   int panes = 0;
   float brightest = 1.0e6;  // light met after a blurred reflection counts as at most this bright, or it leaves dots
   vec3 last_point = ro;
   float last_chance = -1.0;  // how likely the last bounce took this direction, per solid angle; -1 for a sharp mirror
#ifdef SCENE_HAS_SKY
   float sun_chance = -1.0;    // see sunMet()
   float brightest_sun = 0.0;  // see addSun()
#endif
#ifdef SCENE_HAS_WATER
   bool below = underWater(ro);
   if (below)
   {
      enterWater(ro.xy);
   }
#endif
   for (int bounce = 0; bounce <= u_bounces; bounce++)
   {
      float t = pathMarch(ro, rd, t_min, t_max);
      bool in_air = true;
#ifdef SCENE_HAS_WATER
      float t_water = waterHit(ro, rd, t_min, (t < 0.0) ? 1.0e6 : t, below);
      bool on_water = t_water >= 0.0;
      t = on_water ? t_water : t;
      if (below)
      {
         float way = (t < 0.0) ? 1.0e6 : t;
         light += share * waterGlow(ro, rd, way);
         share *= exp(-waterLoss() * way);
         in_air = false;
      }
#endif
      if (in_air && (u_haze.a > 0.0))
      {
#ifdef SCENE_HAS_SKY
         float clear = (t < 0.0) ? 1.0 : exp(-t * u_haze.a);  // the sky brings its own haze
#else
         float clear = (t < 0.0) ? 0.0 : exp(-t * u_haze.a);
#endif
         light += share * (1.0 - clear) * u_haze.rgb;
         share *= clear;
      }
      if (t < 0.0)
      {
         light += share * surroundings(rd, seen_directly);
#ifdef SCENE_HAS_SKY
         addSun(light, share * sunMet(rd, sun_chance), brightest_sun);
#endif
         break;
      }
      vec3 p = ro + rd * t;
      if (bounce == 0)
      {
         path_detail = max(PATH_DETAIL_FRACTION * t, 0.0001);
      }
#ifdef SCENE_HAS_WATER
      bool bends = false;
      vec3 n = on_water ? waterNormal(p.xy) : pathNormal(p);
      surface_normal = n;
      Surface surface;
      if (on_water)
      {
         surface = waterSurface(p, bends);
         n = bends ? n : waterFoamNormal(n);
         enterWater(p.xy);
      }
      else
      {
         surface = surfaceAt(p, n);
         below = underWater(p + n * 6.0 * path_detail);
      }
#else
      vec3 n = pathNormal(p);
      surface_normal = n;
      surface_ray = rd;
      Surface surface = surfaceAt(p, n);
#endif
      // The last bounce already asked the lamps for their light. A lamp met by chance as well counts by how much better
      // chance finds it than asking (the power heuristic).
      float counted = 1.0;
#ifdef SCENE_HAS_LAMPS
      if ((last_chance >= 0.0) && any(greaterThan(surface.emission, vec3(0.0))))
      {
         float area = sceneLampArea(surface.object_id, last_point, p);
         if (area > 0.0)
         {
            float away = distance(last_point, p);
            float asked = away * away / max(area * abs(dot(n, rd)), 1.0e-6);
            counted = last_chance * last_chance / (last_chance * last_chance + asked * asked);
         }
      }
#endif
      light += share * counted * min(surface.emission, vec3(brightest));
      n = (dot(n, rd) > 0.0) ? -n : n;
      n = bumpedNormal(n, rd);
      float start = 6.0 * path_detail;

      // a mirror-like coat over the body colour; metals have only the coat, in their own colour
      vec3 facet = facetNormal(n, surface.roughness);
      vec3 mirrored = reflect(rd, facet);
      vec3 f0 = mix(vec3(0.04), surface.color, surface.metallic);
      vec3 coat = fresnelSchlick(max(dot(-rd, facet), 0.0), f0);
#ifdef SCENE_HAS_WATER
      if (bends)
      {
         f0 = vec3(0.02);
         coat = vec3(waterMirror(max(dot(-rd, facet), 0.001), below));
      }
#endif
      float coat_chance = clamp(max(coat.r, max(coat.g, coat.b)), 0.05, 1.0);
      if (surface.metallic >= 0.999)
      {
         coat_chance = 1.0;
      }
      float alpha = max(surface.roughness * surface.roughness, 0.0005);
      bool sharp = surface.roughness < SHARP;
#ifdef SCENE_HAS_LAMPS
      {
         vec3 to_lamp;
         float solid_angle;
         vec3 glow = glowLight(p, n, start, to_lamp, solid_angle);
         if (glow != vec3(0.0))
         {
            vec3 whole_coat = fresnelSchlick(max(dot(-rd, n), 0.0), f0);
            vec3 reflected = (1.0 - whole_coat) * (1.0 - surface.metallic) * (1.0 - surface.transmission) * surface.color * dot(n, to_lamp) / PI_PATH;
            if (!sharp)
            {
               vec3 half_way = normalize(to_lamp - rd);
               float facing = max(dot(-rd, half_way), 0.001);
               float chance = facetChance(dot(n, half_way), facing, alpha);
               float asked = 1.0 / solid_angle;
               reflected += fresnelSchlick(facing, f0) * chance * asked * asked / (asked * asked + chance * chance);
            }
            light += share * glow * reflected;
         }
      }
#endif
#ifdef SCENE_HAS_SKY
      addSun(light, share * sunLight(p, n, rd, surface, f0, alpha, start), brightest_sun);
#endif
      if (random() < coat_chance)
      {
         if (dot(mirrored, n) <= 0.0)
         {
            break;
         }
         share *= coat / coat_chance;
         last_chance = sharp ? -1.0 : facetChance(dot(n, facet), max(dot(-rd, facet), 0.001), alpha);
#ifdef SCENE_HAS_SKY
         sun_chance = facetChance(dot(n, facet), max(dot(-rd, facet), 0.001), alpha);
#endif
         rd = mirrored;
         brightest = 1.0e6;
      }
      else
      {
         share *= (1.0 - coat) * (1.0 - surface.metallic) / (1.0 - coat_chance);
         share *= surface.color;
#ifdef SCENE_HAS_WATER
         if (bends)
         {
            rd = refract(rd, facet, below ? WATER_INDEX : (1.0 / WATER_INDEX));
            if (rd == vec3(0.0))
            {
               break;
            }
            below = !below;
            ro = p;
            t_min = start;
            t_max = 1.0e6;
            bounce -= (panes < MAX_PANES) ? 1 : 0;
            panes++;
            continue;
         }
#endif
         if (random() < surface.transmission)
         {
            // thin glass: straight on through, tinted once for the whole pane, so walk to its far side
            float inside = start;
            float spread = frosted(surface.roughness, surface.metallic);
            int most = 24;
            if (spread > 0.0)
            {
               // the march may stop further in front of a thin wall than the wall is thick: start on its surface
               most = 96;
               for (int i = SHADING_ZERO; i < 3; i++)
               {
                  p -= n * map(p);
               }
               inside = 2.0 * path_detail;
            }
            for (int i = SHADING_ZERO; i < most; i++)
            {
               float d = map(p + rd * inside);
               if (d > 2.0 * path_detail)
               {
                  break;
               }
               inside += max(-d, 2.0 * path_detail);
            }
            ro = p + rd * inside;
            t_min = 0.0;
            if ((spread > 0.0) && (random() < spread))
            {
               // the light comes out spread in all directions, and what shines on the far side glows through
               vec3 far_side = -n;
               light += share * lampLight(ro, far_side, start);
#ifdef SCENE_HAS_SKY
               vec3 to_light;
               float squarely = sunFacing(ro, far_side, start, to_light);
               addSun(light, share * skySunlight() * sun_through * squarely / PI_PATH, brightest_sun);
               sun_chance = 0.0;
               brightest_sun = SCATTERED_SUN;
#endif
#ifdef SCENE_HAS_LAMPS
               vec3 to_lamp;
               float solid_angle;
               vec3 glow = glowLight(ro, far_side, start, to_lamp, solid_angle);
               light += share * glow * max(dot(far_side, to_lamp), 0.0) / PI_PATH;
#endif
               rd = diffuseDirection(far_side);
               t_min = start;
               t_max = 1.0e6;
               last_point = ro;
               last_chance = 0.0;
               seen_directly = false;
               brightest = u_firefly_limit;
               continue;
            }
            bounce -= (panes < MAX_PANES) ? 1 : 0;
            panes++;
            continue;
         }
         light += share * lampLight(p, n, start);
         last_chance = 0.0;  // the lamps gave all their light to the matte surface
         rd = diffuseDirection(n);
         brightest = u_firefly_limit;
#ifdef SCENE_HAS_SKY
         sun_chance = 0.0;
         brightest_sun = SCATTERED_SUN;
#endif
      }
      ro = p;
      last_point = p;
      t_min = start;
      t_max = 1.0e6;
      seen_directly = false;

      // dim paths end early, the survivors make up for them
      if (bounce > 1)
      {
         float survival = clamp(max(share.r, max(share.g, share.b)), 0.05, 1.0);
         if (random() > survival)
         {
            break;
         }
         share /= survival;
      }
   }
   return light;
}

// a bright light seen straight on: a glow, a streak across the picture and ghosts mirrored through its centre
vec3 lensFlare(vec2 at, vec2 light, vec4 color)
{
   vec2 d = at - light;
   float r2 = dot(d, d);
   vec3 flare = color.rgb * (0.006 / (r2 + 0.004) + 0.10 * exp(-abs(d.y) * 170.0) * exp(-abs(d.x) * 1.6) * vec3(0.5, 0.8, 1.6));
   for (float i = 0.0; i < 5.0; i++)
   {
      float a = length(at + light * (i * 0.45 - 0.5));
      flare += color.rgb * 0.010 * smoothstep(0.06 + 0.05 * i, 0.05 + 0.045 * i, a) * (vec3(0.6) + 0.4 * cos(i * 2.0 + vec3(0.0, 2.0, 4.0)));
   }
   return flare * color.a;
}

// a random ray through a place of the picture and the lens; reach is how far away the scene ends
void cameraRay(vec2 ndc, out vec3 ro, out vec3 rd, out float reach)
{
   vec4 near_point = u_inverse_view_projection * vec4(ndc, -1.0, 1.0);
   vec4 far_point = u_inverse_view_projection * vec4(ndc, 1.0, 1.0);
   ro = near_point.xyz / near_point.w;
   vec3 ray = far_point.xyz / far_point.w - ro;
   reach = length(ray);
   rd = normalize(ray);
   if (u_lens.x > 0.0)
   {
      // through a random point of the lens, aimed at the point of the plane in focus that the pixel shows
      vec4 middle = u_inverse_view_projection * vec4(0.0, 0.0, 1.0, 1.0);
      vec3 forward = normalize(middle.xyz / middle.w - u_eye);
      vec3 sharp = u_eye + rd * (u_lens.y / dot(rd, forward));
      float angle = 2.0 * PI_PATH * random();
      mat3 lens = basisAround(forward);
      ro = u_eye + (lens[0] * cos(angle) + lens[1] * sin(angle)) * sqrt(random()) * u_lens.x;
      rd = normalize(sharp - ro);
   }
}

#ifdef PATH_FEATURES
// What the noise removal (pathfilter.glsl) knows about each pixel besides its light: which surface it shows. Behind clear
// glass and in polished metal that is the surface seen through or in it.
layout(location = 1) out vec4 out_color;  // rgb: the surface's own colour, a: its squared length
layout(location = 2) out vec4 out_depth;  // x: logarithm of the distance, y: its square, z: 1

const int FEATURE_SURFACES = 6;
const float POLISHED = 0.1;       // roughness
const float LEAST_COAT = 0.04;    // what a black surface still reflects; light is divided by the colour, so never zero
const float NOTHING_MET = 1.0e6;  // mm

void main()
{
   seedRandom(uvec2(gl_FragCoord.xy), uint(u_pass) + 0x40000000u);  // other rays than the light's own passes
   vec2 position = floor(gl_FragCoord.xy) + vec2(random(), random());
   vec3 ro;
   vec3 rd;
   float reach;
   cameraRay(position / u_resolution * 2.0 - 1.0, ro, rd, reach);
   path_detail = 0.001;
   vec3 normal = vec3(0.0);
   vec3 color = vec3(1.0);
   float travelled = 0.0;
   float start = 0.0;
   for (int i = SHADING_ZERO; i < FEATURE_SURFACES; i++)
   {
      float t = pathMarch(ro, rd, start, reach);
      if (t < 0.0)
      {
         normal = vec3(0.0);
         travelled += NOTHING_MET;
         break;
      }
      travelled += t;
      if (i == 0)
      {
         path_detail = max(PATH_DETAIL_FRACTION * t, 0.0001);
      }
      vec3 p = ro + rd * t;
      normal = pathNormal(p);
      surface_normal = normal;
      Surface surface = surfaceAt(p, normal);
      normal = (dot(normal, rd) > 0.0) ? -normal : normal;
      normal = bumpedNormal(normal, rd);
      bool clear = surface.transmission > 0.5;
      bool mirror = (surface.metallic > 0.5) && (surface.roughness < POLISHED);
      color *= surface.color + ((clear || mirror) ? 0.0 : LEAST_COAT);
      if (!clear && !mirror)
      {
         break;
      }
      ro = p;
      start = 6.0 * path_detail;
      if (mirror)
      {
         rd = reflect(rd, normal);
         continue;
      }
      // on through the glass, to its far side
      for (int j = SHADING_ZERO; j < 24; j++)
      {
         float d = map(p + rd * start);
         if (d > 2.0 * path_detail)
         {
            break;
         }
         start += max(-d, 2.0 * path_detail);
      }
   }
   if (any(isnan(normal)) || any(isnan(color)))
   {
      normal = vec3(0.0);
      color = vec3(1.0);
   }
   color = max(color, vec3(LEAST_COAT));
   float depth = log(max(travelled, 0.001));
   out_light = vec4(normal, 1.0);
   out_color = vec4(color, dot(color, color));
   out_depth = vec4(depth, depth * depth, 1.0, 0.0);
}
#else
void main()
{
   if (u_resolve != 0)
   {
      vec2 corner = gl_FragCoord.xy / u_resolution * 2.0 - 1.0;
      vec4 sum = texelFetch(u_light, ivec2(gl_FragCoord.xy), 0);
      out_light = vec4(toDisplay(sum.rgb / max(sum.a, 1.0) * u_exposure * (1.0 - u_vignette * dot(corner, corner))), 1.0);
      return;
   }
   seedRandom(uvec2(gl_FragCoord.xy), uint(u_pass));
   vec2 position = floor(gl_FragCoord.xy) + vec2(random(), random());
   vec2 ndc = position / u_resolution * 2.0 - 1.0;
   vec3 ro;
   vec3 rd;
   float reach;
   cameraRay(ndc, ro, rd, reach);
   path_detail = 0.001;
   vec3 light = followPath(ro, rd, reach);
   vec2 at = ndc * vec2(u_resolution.x / u_resolution.y, 1.0);
   for (int i = 0; i < u_flare_count; i++)
   {
      light += lensFlare(at, u_flares[2 * i].xy, u_flares[2 * i + 1]);
   }
   // a broken path (NaN or infinite) is left out instead of spoiling the pixel for good
   bool sound = !any(isnan(light)) && !any(isinf(light));
   out_light = sound ? vec4(min(light, vec3(u_firefly_limit)), 1.0) : vec4(0.0);
#ifdef SCENE_HAS_SKY
   sound = sound && !any(isnan(sun_seen)) && !any(isinf(sun_seen));
   out_light = sound ? (out_light + vec4(min(sun_seen, vec3(BRIGHTEST_GLINT)), 0.0)) : vec4(0.0);
#endif
}
#endif
