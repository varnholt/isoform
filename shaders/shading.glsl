// Shared renderer code: used by the editor viewport (GLSL 4.50) and by the Shadertoy export (GLSL ES 3.00),
// so both show the same picture. Needs map(), mapSurface() and mapTransmission() from the generated scene code.
// World units are millimetres, Z is up.
//
// Functions:
//   float raymarch(vec3 ro, vec3 rd, float t_min, float t_max)  distance along the ray to the surface, or -1.0
//   vec3 sceneNormal(vec3 p, float t)                           surface normal; t (ray distance) scales the epsilon
//   vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s, float hit_tolerance)
//                                                               lit colour in linear space; hit_tolerance is how far
//                                                               from the surface the march may have stopped
//   vec3 shadeHit(vec3 ro, vec3 rd, float t, float t_max, vec3 n, Surface s, out vec3 behind, bool draft)
//                                                               lit colour seen along a ray from its first hit,
//                                                               looking through see-through surfaces; behind is how
//                                                               much of what lies past the last one still shows
//   vec3 background(vec3 rd)                                    sky colour in linear space
//   vec3 toDisplay(vec3 linear)                                 tone map and gamma for the screen
//   vec3 lightKeyDirection(), lightFillDirection()               the two brightest lights, as directions towards them;
//                                                               the atmosphere and reflections follow them
// Lights come from the generated scene code: sceneLight(i) for i below SCENE_LIGHT_COUNT. A scene without lights
// keeps the built-in studio key and fill, so older scenes look as they did.

// zero the compiler cannot see through: loops that start here are not unrolled, which keeps big scenes
// from inlining map() many times over and compiling for minutes
#define SHADING_ZERO int(min(gl_FragCoord.x, 0.0))

#ifndef SHADERTOY_EXPORT
// the cost view (COST_VIEW) counts map() evaluations by what they are for; see cost_stage in the scene code
#ifdef COST_VIEW
#define COST_ENTER(stage) int cost_previous = cost_stage; cost_stage = stage
#define COST_LEAVE cost_stage = cost_previous
#else
#define COST_ENTER(stage)
#define COST_LEAVE
#endif

// The viewport reads a stored copy of the distance far from surfaces (bakeddistance.glsl); elsewhere every step
// computes the scene.
#ifndef BAKED_DISTANCE
bool storedMarchDistance(vec3 p, out float d)
{
   d = 0.0;
   return false;
}

float marchDistance(vec3 p)
{
   return map(p);
}

float shadowDistance(vec3 p, bool compute_near, out bool measured, out float slack)
{
   measured = true;
   slack = 0.0;
   return map(p);
}

float occlusionDistance(vec3 p)
{
   return map(p);
}
#endif
#endif

const int RAYMARCH_MAX_STEPS = 256;
const float RAYMARCH_STEP_SCALE = 0.9;  // below 1 so deformed fields (twist, bend) are not overshot
const float RAYMARCH_HIT_FRACTION = 0.0004;  // hit tolerance as a fraction of the ray distance
const float RAYMARCH_MIN_HIT = 0.002;  // millimetres
const int SEE_THROUGH_LAYERS = 4;  // glass surfaces a view ray passes; the one after that is shaded as opaque
const int SEE_THROUGH_SHADOW_LAYERS = 2;  // glass surfaces a shadow ray passes

// studio key from front right above, fill from back left; unit length so they can be used as they are
const vec3 DEFAULT_KEY_DIRECTION = vec3(0.55347, -0.352208, 0.754732);
const vec3 DEFAULT_FILL_DIRECTION = vec3(-0.744208, 0.620174, 0.248069);

// the first shadow-casting parallel light, or else the first parallel light, as a direction towards it
vec3 lightKeyDirection()
{
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
      SceneLight light = sceneLight(i);
      if ((light.type == 0) && light.cast_shadows)
      {
         return -light.direction;
      }
   }
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
      SceneLight light = sceneLight(i);
      if (light.type == 0)
      {
         return -light.direction;
      }
   }
   return DEFAULT_KEY_DIRECTION;
}

// a second directional light if the scene has one, else the studio fill
vec3 lightFillDirection()
{
   int seen = 0;
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
      SceneLight light = sceneLight(i);
      if (light.type == 0)
      {
         if (seen > 0)
         {
            return -light.direction;
         }
         seen++;
      }
   }
   return DEFAULT_FILL_DIRECTION;
}

// the sky around a surface: neutral, following the bright key light for a hint of its colour
vec3 ambientLight()
{
   if (SCENE_LIGHT_COUNT == 0)
   {
      return vec3(1.0);
   }
   vec3 sum = vec3(0.0);
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
      SceneLight light = sceneLight(i);
      sum += light.color * light.intensity;
   }
   // the sky is lit by the lamps too, but never so much that it flattens the picture
   return clamp(sum * 0.12, vec3(0.22), vec3(1.0));
}

// Perspective rays spread with distance. Parallel rays instead have a fixed
// pixel footprint, so the viewport caps their precision scale at the view height.
float ray_precision_limit = 1e30;
// below 1 where a zoomed lens or a large picture makes pixels narrower than the hit tolerance suits: fine relief seen from
// far away would otherwise be smoothed over; the viewport sets it
float ray_precision_scale = 1.0;
// how much coarser than RAYMARCH_HIT_FRACTION a march may stop: an image drawn at a fraction of the resolution has
// pixels that many times wider, so it needs no finer hits
float hit_coarseness = 1.0;

// how many hit tolerances, at a coarseness of 1, a pixel of the picture is wide; the viewport sets it
float pixel_tolerances = 2.5;

float hitTolerance(float t)
{
   return max(RAYMARCH_MIN_HIT, RAYMARCH_HIT_FRACTION * ray_precision_scale * hit_coarseness * min(t, ray_precision_limit));
}

#ifndef SHADERTOY_EXPORT
float raymarch(vec3 ro, vec3 rd, float t_min, float t_max)
{
   float t = t_min;
   for (int i = 0; i < RAYMARCH_MAX_STEPS; i++)
   {
      float d = marchDistance(ro + rd * t);
      if (abs(d) < hitTolerance(t))
      {
         return t;
      }
      t += d * RAYMARCH_STEP_SCALE;
      if (t > t_max)
      {
         break;
      }
   }
   return -1.0;
}

vec3 sceneNormal(vec3 p, float t)
{
   // tetrahedron sampling: four map() calls instead of six
   float e = max(0.0005 * ray_precision_scale * min(t, ray_precision_limit), 0.001);
   // a loop the compiler cannot unroll, so map() is inlined once here instead of four times (iq's trick);
   // the directions are (1,-1,-1), (-1,-1,1), (-1,1,-1), (1,1,1)
   COST_ENTER(2);
   vec3 n = vec3(0.0);
   for (int i = SHADING_ZERO; i < 4; i++)
   {
      vec3 k = 2.0 * vec3(((i + 3) >> 1) & 1, (i >> 1) & 1, i & 1) - 1.0;
      n += k * map(p + k * e);
   }
   COST_LEAVE;
   return normalize(n);
}

float ambientOcclusion(vec3 p, vec3 n)
{
   COST_ENTER(2);
   float occlusion = 0.0;
   float falloff = 1.0;
   for (int i = SHADING_ZERO + 1; i <= 5; i++)
   {
      float h = 0.8 * float(i);  // millimetres
      occlusion += (h - occlusionDistance(p + n * h)) * falloff;
      falloff *= 0.7;
   }
   COST_LEAVE;
   return clamp(1.0 - 0.18 * occlusion, 0.0, 1.0);
}
#endif

// True when the picture shows more detail here than the stored field holds. A wall thinner than the store's sample spacing
// can lie between the samples, and then the store has a hole there. That is too small to see when the whole model fills
// the picture, but not close up, or on a small shape in a large scene.
bool storeIsCoarse(float hit_tolerance)
{
#ifdef BAKED_DISTANCE
   const float visible_spacing = 2.0;  // in pixels
   float pixel = pixel_tolerances * hit_tolerance / hit_coarseness;
   return bakeEnabled() && (bake_limits.y > visible_spacing * pixel);
#else
   return false;
#endif
}

// where a shadow ray starts: off the surface by more than the stored field may be wrong when it reads only that
float shadowStart(float hit_tolerance)
{
   float start = max(0.05, 4.0 * hit_tolerance);
#ifdef BAKED_DISTANCE
   if (bakeEnabled() && !storeIsCoarse(hit_tolerance))
   {
      start = max(start, 2.0 * bake_limits.y);
   }
#endif
   return start;
}

#ifndef SHADERTOY_EXPORT
// from a hit at t, steps through the solid behind it (negative distance) and returns where the ray is out again
float passThrough(vec3 ro, vec3 rd, float t, float t_max)
{
#ifdef BAKED_DISTANCE
   // in the fast mode each step goes the whole distance to the surface plus the tolerance, so the march ends in a few
   // steps instead of creeping up to the exit; the stored field cannot be used here, a pane is thinner than its spacing
   if (bakeEnabled())
   {
      for (int i = 0; i < 96; i++)
      {
         float d = map(ro + rd * t);
         if ((d > 2.0 * hitTolerance(t)) || (t > t_max))
         {
            break;
         }
         t += abs(d) + hitTolerance(t);
      }
      return t;
   }
#endif
   for (int i = 0; i < 96; i++)
   {
      float d = map(ro + rd * t);
      if ((d > 2.0 * hitTolerance(t)) || (t > t_max))
      {
         break;
      }
      t += max(abs(d) * RAYMARCH_STEP_SCALE, hitTolerance(t));
   }
   return t;
}

float softShadow(vec3 ro, vec3 rd, float t_min, float t_max, float sharpness, bool compute_near)
{
   // iq's soft shadow: the closest miss along the ray decides the penumbra. Glass lets part of the light through,
   // and the penumbra gathered while approaching it is dropped, so it casts a lighter shadow without dark rims.
   // The march up to the next glass surface is a loop of its own that only calls map(): with the material lookup
   // inside it, every step paid for the code of the whole surface function.
   // sharpness is how far away the light is over how large it is: a big or near lamp gives a small value and a
   // wide, soft penumbra (see shadowSharpness).
   // compute_near: do not trust the stored field near surfaces (see storeIsCoarse).
   COST_ENTER(1);
   float penumbra = 1.0;
   float light = 1.0;
   float t = t_min;
   int steps = 0;
   for (int layer = SHADING_ZERO; layer <= SEE_THROUGH_SHADOW_LAYERS; layer++)
   {
      bool hit = false;
      for (; steps < 64; steps++)
      {
         bool measured;
         float slack;
         float h = shadowDistance(ro + rd * t, compute_near, measured, slack);
         if (h < hitTolerance(t))
         {
            hit = true;
            break;
         }
         // a mere bound on the distance would darken the penumbra where nothing is near
         if (measured)
         {
            penumbra = min(penumbra, sharpness * h / t);
         }
         t += clamp(h - slack, 0.05, 20.0);
         if ((penumbra < 0.002) || (t > t_max))
         {
            break;
         }
      }
      if (!hit)
      {
         break;
      }
      steps++;
      float transmission = (layer < SEE_THROUGH_SHADOW_LAYERS) ? mapTransmission(ro + rd * t) : 0.0;
      if (transmission <= 0.0)
      {
         COST_LEAVE;
         return 0.0;
      }
      light *= transmission * 0.85;
      penumbra = 1.0;
      t = passThrough(ro, rd, t, t_max);
      if ((t > t_max) || (steps >= 64))
      {
         break;
      }
   }
   COST_LEAVE;
   return clamp(penumbra, 0.0, 1.0) * light;
}
#endif

// a studio sweep from the colour straight below to the colour straight above
vec3 backdrop(vec3 rd, vec3 below, vec3 above)
{
   float up = clamp(rd.z * 0.5 + 0.5, 0.0, 1.0);
   float sweep = pow(up, 1.6);
   return mix(below, above, sweep);
}

vec3 background(vec3 rd)
{
#ifdef SCENE_HAS_SKY
   return skyLight(rd) + skyDisc(rd);
#endif
   // Near black at the bottom, lifting to a soft grey above, so a dark model stands out from the backdrop and its
   // lit edges read.
   return backdrop(rd, vec3(0.012, 0.013, 0.016), vec3(0.16, 0.17, 0.20));
}

// A soft box window around `centre`, seen along `dir`: half extents in tangent units, soft edges `blur`.
// A glossy surface mirrors the windows; a rough one sees only their soft glow.
float softBox(vec3 dir, vec3 centre, vec2 half_size, float blur)
{
   float along = dot(dir, centre);
   if (along <= 0.0)
   {
      return 0.0;
   }
   vec3 up = (abs(centre.z) < 0.99) ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
   vec3 u = normalize(cross(up, centre));
   vec3 v = cross(centre, u);
   vec2 q = abs(vec2(dot(dir, u), dot(dir, v))) / along;
   vec2 edge = 1.0 - smoothstep(half_size - blur, half_size + blur, q);
   return edge.x * edge.y;
}

// Studio environment in linear light: a neutral dome with a warm key soft box, a cool fill box and a rim strip.
// `roughness` widens the boxes so rough surfaces see a soft glow instead of sharp windows.
vec3 studioEnvironment(vec3 dir, float roughness)
{
   float r = clamp(roughness, 0.0, 1.0);
   float up = clamp(dir.z * 0.5 + 0.5, 0.0, 1.0);
   vec3 env = mix(vec3(0.11, 0.12, 0.14), vec3(0.40, 0.44, 0.52), up);
   env += vec3(0.10, 0.11, 0.13) * exp(-dir.z * dir.z * 14.0);
   // soft edges for a mirror, wide blur for a rough surface
   float blur = mix(0.035, 1.1, r * r);
   float key = softBox(dir, normalize(lightKeyDirection()), vec2(0.58, 0.38), blur);
   float fill = softBox(dir, normalize(lightFillDirection()), vec2(0.75, 0.5), blur);
   float rim = softBox(dir, normalize(vec3(-0.2, 0.9, 0.35)), vec2(0.85, 0.1), blur);
   float top = softBox(dir, normalize(vec3(0.1, -0.15, 1.0)), vec2(0.34, 0.34), blur);
   env += vec3(1.0, 0.97, 0.92) * key * 5.2 * (1.0 - 0.65 * r);
   env += vec3(0.5, 0.62, 0.85) * fill * 2.2 * (1.0 - 0.55 * r);
   env += vec3(0.75, 0.8, 0.9) * rim * 1.6 * (1.0 - 0.55 * r);
   env += vec3(1.0, 0.98, 0.95) * top * 1.5 * (1.0 - 0.6 * r);
   return env;
}

// GGX normal distribution (alpha = roughness squared)
float ggxDistribution(float ndh, float alpha)
{
   float a2 = alpha * alpha;
   float d = ndh * ndh * (a2 - 1.0) + 1.0;
   return a2 / max(3.14159265 * d * d, 1e-7);
}

float ggxGeometry(float ndv, float ndl, float roughness)
{
   float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
   float gv = ndv / max(ndv * (1.0 - k) + k, 1e-5);
   float gl = ndl / max(ndl * (1.0 - k) + k, 1e-5);
   return gv * gl;
}

vec3 fresnelSchlick(float cos_theta, vec3 f0)
{
   float t = pow(clamp(1.0 - cos_theta, 0.0, 1.0), 5.0);
   return f0 + (vec3(1.0) - f0) * t;
}

// Cook-Torrance specular plus Lambert diffuse for one light direction; f0 is the specular colour at normal incidence
vec3 brdfLight(vec3 n, vec3 v, vec3 l, vec3 f0, vec3 albedo, float roughness, float ndv, float ndl)
{
   vec3 h = normalize(l + v);
   float ndh = max(dot(n, h), 0.0);
   float vdh = max(dot(v, h), 0.0);
   vec3 f = fresnelSchlick(vdh, f0);
   float alpha = roughness * roughness;
   float d = ggxDistribution(ndh, alpha);
   float g = ggxGeometry(ndv, ndl, roughness);
   vec3 spec = f * d * g / max(4.0 * ndv * ndl, 1e-4);
   vec3 diffuse = albedo * 1.5707963 * (vec3(1.0) - f);
   return (diffuse + spec) * ndl;
}

// iq's penumbra factor for a light of the given size in millimetres, seen from a point this far away. A
// parallel light has no distance: its size counts against 100 mm, so the default of 10 keeps the studio edge.
float shadowSharpness(SceneLight light, float distance)
{
   float size = max(light.softness, 1.0);
   return (light.type == 0) ? 100.0 / size : max(distance, 1.0) / size;
}

// how much of a light reaches a point, and the direction towards it
void sampleLight(SceneLight light, vec3 p, out vec3 to_light, out float attenuation)
{
   if (light.type == 0)
   {
      to_light = -light.direction;
      attenuation = 1.0;
      return;
   }
   vec3 delta = light.position - p;
   float distance = length(delta);
   to_light = delta / max(distance, 0.0001);
   float reach = clamp(distance / light.range, 0.0, 1.0);
   // 3ds Max style decay: full brightness nearby, nothing at the range, a smooth curve between
   float edge = 1.0 - reach * reach * reach * reach;
   attenuation = edge * edge / (1.0 + 16.0 * reach * reach);
   if (light.type == 2)
   {
      attenuation *= smoothstep(light.cos_falloff, light.cos_hotspot, dot(-to_light, light.direction));
   }
}

#ifdef SHADERTOY_EXPORT
// the parts of lightModel() below: the renderer of the export asks for shadows and occlusion itself, between them

// what a surface does with light: its smoothness, the colour it mirrors straight on, and the colour it scatters
float shadingRoughness(Surface s)
{
   return clamp(s.roughness, 0.02, 1.0);
}

vec3 mirrorColor(Surface s)
{
   return mix(vec3(0.04), s.color, s.metallic);
}

vec3 matteColor(Surface s)
{
   return s.color * (1.0 - s.metallic) * (1.0 - s.transmission);
}

const float NO_FOAM = 1.0e30;

// How much of light i is left at a point under water, where it also comes from another direction; all of it above.
// depth is how far under the water it is; foam_at is where the foam on the water still shades it, or NO_FOAM.
vec3 lightThroughWater(int i, SceneLight light, vec3 p, float depth, inout vec3 to_light, out vec3 foam_at)
{
   foam_at = vec3(NO_FOAM);
#ifdef SCENE_HAS_WATER
   if (depth > 0.0)
   {
      vec3 in_air = to_light;
#ifdef SCENE_HAS_SKY
      return (i == SCENE_SUN) ? waterSunUnderFoam(p, depth, in_air, to_light, foam_at) : waterDimming(p, in_air, light.range);
#else
      return waterDimming(p, in_air, light.range);
#endif
   }
#endif
   return vec3(1.0);
}

// The light from all around (sky or studio) that a surface returns, and its own glow; ao is how open the place is and
// depth how far under water. What it mirrors is left to the caller: this much of what is seen from it in that direction.
vec3 surroundingLight(vec3 p, vec3 n, vec3 rd, Surface s, float ao, float depth, out vec3 mirrored, out vec3 mirror_share)
{
   mirrored = reflect(rd, n);
   mirror_share = vec3(0.0);
   float roughness = shadingRoughness(s);
   vec3 f0 = mirrorColor(s);
   vec3 albedo = matteColor(s);
#ifdef SCENE_HAS_WATER
   if (depth > 0.0)
   {
      // no glossy film under water; daylight fades on its way down
      return albedo * waterSkylight() * ao * exp(-waterLoss() * max(waterLevel() - p.z, 0.0)) + s.emission;
   }
#endif
   // environment: diffuse irradiance from the dome and a blurred studio reflection for the specular part
#ifdef SCENE_HAS_SKY
   vec3 color = albedo * skyAmbient(n) * ao;
#else
   vec3 irradiance = mix(vec3(0.10, 0.11, 0.13), vec3(0.36, 0.40, 0.47), clamp(0.5 + 0.5 * n.z, 0.0, 1.0));
   vec3 color = albedo * irradiance * ao * ambientLight();
#endif
   // Grazing reflections are capped and rough surfaces reflect less of the studio, so a matte body keeps
   // the shading the lights give it instead of turning into a flat grey sheen.
   vec3 fresnel_env = f0 + (max(vec3(mix(1.0, 0.35, roughness)), f0) - f0) * pow(clamp(1.0 - max(dot(n, -rd), 0.0), 0.0, 1.0), 5.0);
   mirror_share = fresnel_env * ao * mix(1.0, 0.18, roughness);
   return color + s.emission;
}
#else
// shared lighting for full and draft shading: the scene lights plus the studio environment
vec3 lightModel(vec3 p, vec3 n, vec3 rd, Surface s, bool draft, float hit_tolerance)
{
   vec3 v = -rd;
   float ndv = max(dot(n, v), 0.0);
   float roughness = clamp(s.roughness, 0.02, 1.0);
   vec3 f0 = mix(vec3(0.04), s.color, s.metallic);
   vec3 albedo = s.color * (1.0 - s.metallic) * (1.0 - s.transmission);
   float ao = draft ? 1.0 : ambientOcclusion(p, geometricNormal(n));
#ifdef SCENE_HAS_WATER
   bool submerged = !draft && underWater(p);
#endif

   bool compute_near = storeIsCoarse(hit_tolerance);
   vec3 color = vec3(0.0);
   if (SCENE_LIGHT_COUNT == 0)
   {
      // a scene without lights: the studio key and fill, as before scene lights existed
      float key_ndl = max(dot(n, DEFAULT_KEY_DIRECTION), 0.0);
      if (key_ndl > 0.0)
      {
         float shadow = draft ? 1.0 : softShadow(p + geometricNormal(n) * 0.01, DEFAULT_KEY_DIRECTION, shadowStart(hit_tolerance), 1000.0, 10.0, compute_near);
         shadow *= reliefTerminator(DEFAULT_KEY_DIRECTION);
         color += brdfLight(n, v, DEFAULT_KEY_DIRECTION, f0, albedo, roughness, ndv, key_ndl) * shadow * vec3(1.0, 0.96, 0.9) * 2.6;
      }
      float fill_ndl = max(dot(n, DEFAULT_FILL_DIRECTION), 0.0);
      if (fill_ndl > 0.0)
      {
         color += brdfLight(n, v, DEFAULT_FILL_DIRECTION, f0, albedo, roughness, ndv, fill_ndl) * vec3(0.55, 0.62, 0.75) * 0.7;
      }
   }
   else
   {
      for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
      {
         SceneLight light = sceneLight(i);
         vec3 to_light;
         float attenuation;
         sampleLight(light, p, to_light, attenuation);
         if (attenuation <= 0.0)
         {
            continue;
         }
         vec3 through = vec3(1.0);
#ifdef SCENE_HAS_WATER
         if (submerged)
         {
            vec3 in_air = to_light;
#ifdef SCENE_HAS_SKY
            through = (i == SCENE_SUN) ? waterSun(p, in_air, to_light) : waterDimming(p, in_air, light.range);
#else
            through = waterDimming(p, in_air, light.range);
#endif
         }
#endif
         float ndl = dot(n, to_light);
         if (ndl <= 0.0)
         {
            continue;
         }
         float shadow = 1.0;
         if (light.cast_shadows && !draft)
         {
            // the ray stops at the light for a lamp; a parallel light reaches the whole scene
            float distance = length(light.position - p);
            float far = (light.type == 0) ? 1000.0 : max(distance - 1.0, 0.0);
            shadow = softShadow(p + geometricNormal(n) * 0.01, to_light, shadowStart(hit_tolerance), far, shadowSharpness(light, distance), compute_near);
         }
         shadow *= reliefTerminator(to_light);
         color += brdfLight(n, v, to_light, f0, albedo, roughness, ndv, ndl) * light.color * light.intensity * attenuation * shadow * through;
      }
   }
#ifdef SCENE_HAS_WATER
   if (submerged)
   {
      // no glossy film under water; daylight fades on its way down
      return color + albedo * waterSkylight() * ao * exp(-waterLoss() * max(waterLevel() - p.z, 0.0)) + s.emission;
   }
#endif
   // environment: diffuse irradiance from the dome and a blurred studio reflection for the specular part
#ifdef SCENE_HAS_SKY
   color += albedo * skyAmbient(n) * ao;
   vec3 mirrored = reflect(rd, n);
   vec3 reflection = mix(skyLight(mirrored), skyAmbient(mirrored), roughness);
#else
   vec3 irradiance = mix(vec3(0.10, 0.11, 0.13), vec3(0.36, 0.40, 0.47), clamp(0.5 + 0.5 * n.z, 0.0, 1.0));
   color += albedo * irradiance * ao * ambientLight();
   vec3 reflection = studioEnvironment(reflect(rd, n), roughness);
#endif
   // Grazing reflections are capped and rough surfaces reflect less of the studio, so a matte body keeps
   // the shading the lights give it instead of turning into a flat grey sheen.
   vec3 fresnel_env = f0 + (max(vec3(mix(1.0, 0.35, roughness)), f0) - f0) * pow(clamp(1.0 - ndv, 0.0, 1.0), 5.0);
   color += reflection * fresnel_env * ao * mix(1.0, 0.18, roughness);
   return color + s.emission;
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s, float hit_tolerance)
{
#ifdef SCENE_HAS_WATER
   wetten(s, p);
#endif
   return lightModel(p, n, rd, s, false, hit_tolerance);
}

// Quick shading while modelling: the same light model without shadows or ambient occlusion.
vec3 shadeDraft(vec3 rd, vec3 n, Surface s)
{
   return lightModel(vec3(0.0), n, rd, s, true, 0.0);
}

vec3 shadeHit(vec3 ro, vec3 rd, float t, float t_max, vec3 n, Surface s, out vec3 behind, bool draft)
{
   // a see-through surface adds its own reflection and highlight, then the ray goes on past the solid behind it
   // and whatever it meets next shows through, tinted by the glass colour (a mild shift through the thickness)
   vec3 color = vec3(0.0);
   behind = vec3(1.0);
   // Share the continuation march and surface lookup so the compiler only inlines the scene once for both modes.
   int limit = draft ? 1 : SEE_THROUGH_LAYERS;
   for (int layer = SHADING_ZERO; layer <= limit; layer++)
   {
      if (layer == limit)
      {
         s.transmission = 0.0;
      }
      // the light a frosted surface lets through is only followed in path traced pictures; here it looks solid
      s.transmission *= 1.0 - frosted(s.roughness, s.metallic);
      if (draft)
      {
         color += behind * (1.0 - 0.85 * s.transmission) * shadeDraft(rd, bumpedNormal(n, rd), s);
      }
      else
      {
         color += behind * shadeSurface(ro + rd * t, bumpedNormal(n, rd), rd, s, hitTolerance(t));
      }
      if (s.transmission <= 0.0)
      {
         behind = vec3(0.0);
         break;
      }
      float fresnel = 0.04 + 0.96 * pow(1.0 - clamp(dot(n, -rd), 0.0, 1.0), 5.0);
      behind *= s.color * s.transmission * (draft ? 0.85 : 1.0 - fresnel);
      // Approximate a parallel-sided pane: restore the incident direction at the exit.
      vec3 inside = draft ? rd : refract(rd, faceforward(n, rd, n), 1.0 / 1.12);
      // Retain camera distance for the hit tolerance, including at the entry point.
      COST_ENTER(3);
      float thickness = passThrough(ro + (rd - inside) * t, inside, t, t_max) - t;
      ro += (inside - rd) * thickness;
      float exit_t = t + thickness;
      t = raymarch(ro, rd, exit_t, t_max);
      COST_LEAVE;
      // A pane and an opaque solid can share one continuous negative interval.
      // On a miss, check the far boundary before showing the background through it.
      bool missed = t < 0.0;
      if (missed)
      {
         t = exit_t;
      }
      vec3 p = ro + rd * t;
      n = sceneNormal(p, t);
      surface_normal = n;
      surface_ray = rd;
      s = mapSurface(p);
      if (missed && s.transmission > 0.0)
      {
         break;
      }
   }
   return color;
}
#endif

#ifndef SHADERTOY_EXPORT
#ifdef SCENE_HAS_WATER
// what comes from outside the scene along rd
vec3 lightFromOutside(vec3 rd)
{
#ifdef SCENE_HAS_SKY
   return skyLight(rd);
#else
   return studioEnvironment(rd, 0.0) * ambientLight();
#endif
}

// quick look at the water in front of a colour the straight ray found behind it, dist mm further on
vec3 tintByWater(vec3 color, vec3 ro, vec3 rd, float t_water, float dist)
{
   vec3 p = ro + rd * t_water;
   vec3 n = waterFacingNormal(waterNormal(p.xy), rd);
   vec3 mirrored = reflect(rd, n);
   mirrored.z = abs(mirrored.z);
   vec3 seen = color * exp(-waterLoss() * dist) + waterGlow(p, rd, dist);
   return mix(seen, lightFromOutside(mirrored), waterMirror(max(dot(-rd, n), 0.01), false));
}

// the water's surface at t_water: the scene or the sky in its mirror, what lies behind it, the sun's glitter and foam
vec3 shadeWater(vec3 ro, vec3 rd, float t_water, float t_max, bool below)
{
   vec3 p = ro + rd * t_water;
   vec3 n = below ? -waterNormal(p.xy) : waterFacingNormal(waterNormal(p.xy), rd);
   float facing = dot(-rd, n);
   if (facing < 0.02)
   {
      n = normalize(n - rd * (0.02 - facing));
      facing = 0.02;
   }
   float mirror = waterMirror(facing, below);
   vec3 color = vec3(0.0);
   // one loop for both ways, so the compiler puts the scene in only once
   for (int way = SHADING_ZERO; way < 2; way++)
   {
      bool reflected = way == 0;
      vec3 dir = reflected ? reflect(rd, n) : refract(rd, n, below ? WATER_INDEX : (1.0 / WATER_INDEX));
      float share = reflected ? mirror : (1.0 - mirror);
      if ((share <= 0.004) || (dir == vec3(0.0)))
      {
         continue;
      }
      bool in_water = reflected == below;
      if (in_water == (dir.z > 0.0))
      {
         dir = normalize(vec3(dir.xy, in_water ? -0.004 : 0.004));  // steep waves: not back through the surface
      }
      float t = raymarch(p, dir, 0.05, t_max);
      vec3 seen = in_water ? vec3(0.0) : lightFromOutside(dir);
      if (t > 0.0)
      {
         vec3 q = p + dir * t;
         vec3 normal = sceneNormal(q, t + t_water);
         surface_normal = normal;
         Surface s = mapSurface(q);
         s.transmission = 0.0;
         seen = shadeSurface(q, bumpedNormal(normal, dir), dir, s, hitTolerance(t + t_water));
      }
      if (in_water)
      {
         float dist = (t > 0.0) ? t : 1.0e6;
         seen = seen * exp(-waterLoss() * dist) + waterGlow(p, dir, dist);
      }
      color += share * seen;
   }
   if (!below)
   {
#ifdef SCENE_HAS_SKY
      vec3 half_way = normalize(skyToSun() - rd);
      float glitter = ggxDistribution(max(dot(n, half_way), 0.0), 0.012) * waterMirror(max(dot(-rd, half_way), 0.01), false) / (4.0 * facing);
      color += min(skySunlight() * glitter * step(0.0, dot(n, skyToSun())), vec3(20.0));
#endif
      float foam = waterFoam(p);
      if (foam > 0.0)
      {
         Surface white = Surface(0.0, vec3(0.88), 0.9, 0.0, vec3(0.0), 0.0, -1.0);
#ifdef WATER_BREAKS
         vec3 up = waterFoamNormal(n);
#else
         vec3 up = vec3(0.0, 0.0, 1.0);
#endif
         color = mix(color, lightModel(p, up, rd, white, true, 0.0), foam);
      }
   }
   return color;
}
#endif
#endif

vec3 toDisplay(vec3 linear)
{
   // ACES-style filmic curve (Narkowicz fit): a long shoulder keeps highlights from clipping while the
   // toe holds the shadows dark, which reads as studio light rather than a flat grey wash.
   vec3 x = max(linear, vec3(0.0)) * 0.85;
   vec3 mapped = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
   return pow(mapped, vec3(1.0 / 2.2));
}
