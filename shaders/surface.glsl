// Helpers for material and mask nodes (library/materials, library/masks). Part of every generated scene,
// before the node code. map() is declared here and defined at the end of the scene code.
//
//   struct SurfaceInfo   what a material sees: world position, pattern position (the layer's space), world normal,
//                        and how the shape's surface is built (SurfaceCoordinates), for patterns that run in rows
//   struct Look          what a material returns: colour, roughness, metallic, emission, transmission
//                        (0 opaque .. 1 clear; light passing through is tinted by the colour)
//   float noise(vec3 p)                                   smooth value noise, 0..1, features about 1 unit apart
//   float fbm(vec3 p)                                     four octaves of noise, 0..1
//   float surfaceCurvature(vec3 p, vec3 n, float width)   about +1 on a sharp outer edge, -1 in an inner corner,
//                                                         0 on flat faces; width in mm is how far an edge reaches
//   float surfaceOcclusion(vec3 p, vec3 n, float reach)   0 in the open, towards 1 in cavities narrower than reach (mm)
//   SURFACE_LOOP_ZERO                                     0, but not known to the compiler: start a long loop from it
//                                                         (for (int i = SURFACE_LOOP_ZERO; ...)) and the loop is not
//                                                         unrolled, which keeps big shaders quick to build

// How a shape's surface is built, as a crocheted toy is made part by part: each part starts at a small ring at one end
// and its rows go round the part's own axis to the other end. A shape gives these through the optional entry
// 'SurfaceCoordinates coordinates(vec3 p)' of its node file; shapes without it give noSurfaceCoordinates().
struct SurfaceCoordinates
{
   float part;         // which piece of the shape the point belongs to, from 0 on; -1 when the shape does not say
   float along;        // mm over the surface from the part's start ring towards its other end
   float part_length;  // mm over the surface from the start ring to the end ring
   float around;       // 0..1 around the part's own axis, with the seam (0 and 1) on the back
   float ring;         // mm: the length of the row through the point
   float ring_growth;  // how many mm the row grows per mm along: the ring a little further along is about
                       // ring + ring_growth * distance
};

SurfaceCoordinates noSurfaceCoordinates()
{
   return SurfaceCoordinates(-1.0, 0.0, 0.0, 0.0, 0.0, 0.0);
}

const float surface_tau = 6.2831853;

// 0..1 around an axis, for a point given across it (across.y towards the back): the seam lies on the back, the front
// is at 0.5
float surfaceAround(vec2 across)
{
   return fract(atan(-across.x, -across.y) / surface_tau + 0.5);
}

// the coordinates on a ball of the given radius around the origin, its rows round z from the pole at -z
SurfaceCoordinates ballSurfaceCoordinates(vec3 p, float radius)
{
   float polar = acos(clamp(-p.z / max(length(p), 1.0e-6), -1.0, 1.0));
   return SurfaceCoordinates(
      0.0, polar * radius, 0.5 * surface_tau * radius, surfaceAround(p.xy), surface_tau * radius * sin(polar), surface_tau * cos(polar)
   );
}

struct SurfaceInfo
{
   vec3 position;                   // world, mm
   vec3 local;                      // where the layer's pattern is laid out, by its space setting: the shape as placed
                                    // (object), its own space after its modifiers (follow modifiers) or the world
                                    // position (world)
   vec3 normal;                     // world, unit length
   SurfaceCoordinates coordinates;  // at the point, when the shape says how its surface is built and the node reads it
};

struct Look
{
   vec3 color;
   float roughness;
   float metallic;
   vec3 emission;
   float transmission;
};

// Material nodes written before transmission used the four-argument constructor.
Look materialLook(vec3 color, float roughness, float metallic, vec3 emission, float transmission)
{
   return Look(color, roughness, metallic, emission, transmission);
}

Look materialLook(vec3 color, float roughness, float metallic, vec3 emission)
{
   return Look(color, roughness, metallic, emission, 0.0);
}

float map(vec3 p);

// surface_slot_count (shaders/surfacetracking.glsl) is never negative, but changes while the scene runs
#define SURFACE_LOOP_ZERO min(surface_slot_count, 0)

// set by the renderer before it asks mapSurface() for the look at a hit point
vec3 surface_normal = vec3(0.0, 0.0, 1.0);
vec3 surface_world = vec3(0.0);
// A shape made of several parts sets this in sdf() to the number of the part nearest to p, from 1 on. The Part mask
// reads it to give each part its own material.
float surface_part = 0.0;

// A material layer's bump (scenecodelooks.cpp) leaves its relief's slope in look_bump; mapSurface() averages the slopes
// of the surfaces at the point into surface_bump, and the renderer tilts its shading normal with bumpedNormal().
vec3 look_bump = vec3(0.0);
vec3 surface_bump = vec3(0.0);

// the normal tilted by the relief of the last mapSurface(); rd is the ray, which must still see the side it hit
vec3 bumpedNormal(vec3 n, vec3 rd)
{
#ifdef SCENE_HAS_BUMP
   // the slope along the surface; very steep reliefs are held below about 60 degrees, past which they only look broken
   vec3 slope = surface_bump - n * dot(surface_bump, n);
   float steepness = length(slope);
   slope *= min(steepness, 1.6) / max(steepness, 1.0e-6);
   vec3 tilted = normalize(n - slope);
   // a steep relief seen at a grazing angle would turn the normal away from the eye; keep it facing back a little
   float facing = dot(tilted, -rd) * sign(dot(n, -rd));
   if (facing < 0.05)
   {
      tilted = normalize(tilted + n * sign(dot(n, -rd)) * (0.05 - facing));
   }
   return tilted;
#else
   return n;
#endif
}

// Rays that leave the surface (shadows, occlusion) start from the shape's own normal, which the renderer put in
// surface_normal before mapSurface(): the relief tilts the shading only, it does not lift the surface.
vec3 geometricNormal(vec3 n)
{
#ifdef SCENE_HAS_BUMP
   return surface_normal;
#else
   return n;
#endif
}

// A tilted normal can face a light that the surface itself turns away from; such light fades out instead of
// ending in the noisy shadow the surface casts on itself.
float reliefTerminator(vec3 to_light)
{
#ifdef SCENE_HAS_BUMP
   return smoothstep(0.0, 0.25, dot(surface_normal, to_light));
#else
   return 1.0;
#endif
}

// a layer's look with the low parts of its bump relief darker, and a little deeper in colour, as in the folds of cloth
Look bumpShadedLook(Look look, float height, float shade)
{
   float light = mix(1.0, height, shade);
   look.color *= light * pow(max(look.color, vec3(0.001)), vec3(0.5 * (1.0 - light)));
   return look;
}

Look mixLooks(Look a, Look b, float t)
{
   return Look(mix(a.color, b.color, t), mix(a.roughness, b.roughness, t), mix(a.metallic, b.metallic, t), mix(a.emission, b.emission, t),
               mix(a.transmission, b.transmission, t));
}

float surfaceHash(vec3 p)
{
   p = fract(p * 0.3183099 + 0.1);
   p *= 17.0;
   return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float noise(vec3 p)
{
   vec3 i = floor(p);
   vec3 f = fract(p);
   f = f * f * (3.0 - 2.0 * f);
   return mix(
      mix(mix(surfaceHash(i), surfaceHash(i + vec3(1, 0, 0)), f.x), mix(surfaceHash(i + vec3(0, 1, 0)), surfaceHash(i + vec3(1, 1, 0)), f.x), f.y),
      mix(mix(surfaceHash(i + vec3(0, 0, 1)), surfaceHash(i + vec3(1, 0, 1)), f.x), mix(surfaceHash(i + vec3(0, 1, 1)), surfaceHash(i + vec3(1, 1, 1)), f.x), f.y),
      f.z
   );
}

float fbm(vec3 p)
{
   float sum = 0.0;
   float amplitude = 0.5;
   for (int i = 0; i < 4; i++)
   {
      sum += amplitude * noise(p);
      p = p * 2.03 + vec3(1.7, 9.2, 3.1);
      amplitude *= 0.5;
   }
   return sum / 0.9375;
}

float surfaceCurvature(vec3 p, vec3 n, float width)
{
   // A flat face's distance is linear, so samples around p average to the distance at p. Near an outer edge
   // the samples beyond it read larger, near an inner corner smaller. Eight tetrahedron directions, both signs.
   vec2 k = vec2(1.0, -1.0) * 0.5773503;
   float d0 = map(p);
   float sum = map(p + k.xyy * width) + map(p - k.xyy * width) + map(p + k.yyx * width) + map(p - k.yyx * width) +
               map(p + k.yxy * width) + map(p - k.yxy * width) + map(p + k.xxx * width) + map(p - k.xxx * width);
   return clamp(4.0 * (sum / 8.0 - d0) / width, -1.0, 1.0);
}

float surfaceOcclusion(vec3 p, vec3 n, float reach)
{
   float occlusion = 0.0;
   for (int i = 1; i <= 5; i++)
   {
      float h = reach * float(i) / 5.0;
      occlusion += clamp((h - map(p + n * h)) / h, 0.0, 1.0);
   }
   return occlusion / 5.0;
}
