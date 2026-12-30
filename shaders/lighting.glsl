// The light and the sky of a picture: shared by the live view (shading.glsl, GLSL 4.50) and the Shadertoy export
// (shadertoyrays.glsl, GLSL ES 3.00), so both show the same picture. Comes after the generated scene code and does not
// call its map(). World units are millimetres, Z is up.
//
// Functions:
//   vec3 background(vec3 rd)                                    sky colour in linear space
//   vec3 toDisplay(vec3 linear)                                 tone map and gamma for the screen
//   vec3 lightKeyDirection(), lightFillDirection()               the two brightest lights, as directions towards them;
//                                                               the atmosphere and reflections follow them
//   void sampleLight(...), vec3 brdfLight(...)                  one light at a point, and what the surface returns of it
//   vec3 surroundingLight(...)                                  what the surface returns of the light from all around
// Lights come from the generated scene code: sceneLight(i) for i below SCENE_LIGHT_COUNT. A scene without lights
// keeps the built-in studio key and fill, so older scenes look as they did.

// zero the compiler cannot see through: loops that start here are not unrolled, which keeps big scenes
// from inlining map() many times over and compiling for minutes
#define SHADING_ZERO int(min(gl_FragCoord.x, 0.0))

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
// how much coarser than RAYMARCH_HIT_FRACTION a march may stop: an image drawn at a fraction of the resolution has
// pixels that many times wider, so it needs no finer hits
float hit_coarseness = 1.0;

// how many hit tolerances, at a coarseness of 1, a pixel of the picture is wide; the viewport sets it
float pixel_tolerances = 2.5;

float hitTolerance(float t)
{
   return max(RAYMARCH_MIN_HIT, RAYMARCH_HIT_FRACTION * hit_coarseness * min(t, ray_precision_limit));
}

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
// foam_at is where the foam on the water still shades it, or NO_FOAM.
vec3 lightThroughWater(int i, SceneLight light, vec3 p, inout vec3 to_light, out vec3 foam_at)
{
   foam_at = vec3(NO_FOAM);
#ifdef SCENE_HAS_WATER
   if (underWater(p))
   {
      vec3 in_air = to_light;
#ifdef SCENE_HAS_SKY
      return (i == SCENE_SUN) ? waterSunUnderFoam(p, in_air, to_light, foam_at) : waterDimming(p, in_air, light.range);
#else
      return waterDimming(p, in_air, light.range);
#endif
   }
#endif
   return vec3(1.0);
}

// the light from all around (sky or studio) that a surface returns, and its own glow; ao is how open the place is
vec3 surroundingLight(vec3 p, vec3 n, vec3 rd, Surface s, float ao, bool draft)
{
   float roughness = shadingRoughness(s);
   vec3 f0 = mirrorColor(s);
   vec3 albedo = matteColor(s);
#ifdef SCENE_HAS_WATER
   if (!draft && underWater(p))
   {
      // no glossy film under water; daylight fades on its way down
      return albedo * waterSkylight() * ao * exp(-waterLoss() * max(waterLevel() - p.z, 0.0)) + s.emission;
   }
#endif
   // environment: diffuse irradiance from the dome and a blurred studio reflection for the specular part
#ifdef SCENE_HAS_SKY
   vec3 color = albedo * skyAmbient(n) * ao;
   vec3 mirrored = reflect(rd, n);
   vec3 reflection = mix(skyLight(mirrored), skyAmbient(mirrored), roughness);
#else
   vec3 irradiance = mix(vec3(0.10, 0.11, 0.13), vec3(0.36, 0.40, 0.47), clamp(0.5 + 0.5 * n.z, 0.0, 1.0));
   vec3 color = albedo * irradiance * ao * ambientLight();
   vec3 reflection = studioEnvironment(reflect(rd, n), roughness);
#endif
   // Grazing reflections are capped and rough surfaces reflect less of the studio, so a matte body keeps
   // the shading the lights give it instead of turning into a flat grey sheen.
   vec3 fresnel_env = f0 + (max(vec3(mix(1.0, 0.35, roughness)), f0) - f0) * pow(clamp(1.0 - max(dot(n, -rd), 0.0), 0.0, 1.0), 5.0);
   color += reflection * fresnel_env * ao * mix(1.0, 0.18, roughness);
   return color + s.emission;
}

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
   vec3 n = waterNormal(p.xy);
   vec3 mirrored = reflect(rd, n);
   mirrored.z = abs(mirrored.z);
   vec3 seen = color * exp(-waterLoss() * dist) + waterGlow(p, rd, dist);
   return mix(seen, lightFromOutside(mirrored), waterMirror(max(dot(-rd, n), 0.01), false));
}
#endif

vec3 toDisplay(vec3 linear)
{
   // ACES-style filmic curve (Narkowicz fit): a long shoulder keeps highlights from clipping while the
   // toe holds the shadows dark, which reads as studio light rather than a flat grey wash.
   vec3 x = max(linear, vec3(0.0)) * 0.85;
   vec3 mapped = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
   return pow(mapped, vec3(1.0 / 2.2));
}
