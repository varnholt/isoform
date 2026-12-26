// Helpers for material and mask nodes (library/materials, library/masks). Part of every generated scene,
// before the node code. map() is declared here and defined at the end of the scene code.
//
//   struct SurfaceInfo   what a material sees: world position, pattern position (the layer's space), world normal
//   struct Look          what a material returns: colour, roughness, metallic, emission, transmission
//                        (0 opaque .. 1 clear; light passing through is tinted by the colour), sheen and sheen colour
//                        (0 none .. 1 full: the soft glow of cloth, felt and plush near the outline)
//   float noise(vec3 p)                                   smooth value noise, 0..1, features about 1 unit apart
//   float fbm(vec3 p)                                     four octaves of noise, 0..1
//   float surfaceCurvature(vec3 p, vec3 n, float width)   about +1 on a sharp outer edge, -1 in an inner corner,
//                                                         0 on flat faces; width in mm is how far an edge reaches
//   float surfaceOcclusion(vec3 p, vec3 n, float reach)   0 in the open, towards 1 in cavities narrower than reach (mm)

struct SurfaceInfo
{
   vec3 position;  // world, mm
   vec3 local;     // where the layer's pattern is laid out, by its space setting: the shape as placed (object),
                   // its own space after its modifiers (follow modifiers) or the world position (world)
   vec3 normal;    // world, unit length
};

struct Look
{
   vec3 color;
   float roughness;
   float metallic;
   vec3 emission;
   float transmission;
   float sheen;
   vec3 sheen_color;
};

// A material's Look(...) is renamed to materialLook(...), so nodes written before transmission (four arguments) or
// before sheen (five) still build, with none of it.
Look materialLook(vec3 color, float roughness, float metallic, vec3 emission, float transmission, float sheen, vec3 sheen_color)
{
   return Look(color, roughness, metallic, emission, transmission, sheen, sheen_color);
}

Look materialLook(vec3 color, float roughness, float metallic, vec3 emission, float transmission)
{
   return Look(color, roughness, metallic, emission, transmission, 0.0, vec3(1.0));
}

Look materialLook(vec3 color, float roughness, float metallic, vec3 emission)
{
   return Look(color, roughness, metallic, emission, 0.0, 0.0, vec3(1.0));
}

float map(vec3 p);

// set by the renderer before it asks mapSurface() for the look at a hit point
vec3 surface_normal = vec3(0.0, 0.0, 1.0);
vec3 surface_world = vec3(0.0);
// A shape made of several parts sets this in sdf() to the number of the part nearest to p, from 1 on. The Part mask
// reads it to give each part its own material.
float surface_part = 0.0;
// While surface_flow_wanted is true, a shape may tell in sdf() which way its surface runs near p, from where it hangs on
// towards its free end (Skeleton: from each ball's parent towards the ball). Up to four directions (xyz; zero for
// "every way") with weights (w) that add up to 1, so the way can turn smoothly; surface_flow_reach is the shortest
// distance in mm over which a weight goes from 0 to 1. Surface Noise combs along them ("away from the parent"); a
// shape that sets none (count 0) is combed along its Z axis.
bool surface_flow_wanted = false;
int surface_flow_count = 0;
vec4 surface_flow[4];
float surface_flow_reach = 1.0;

Look mixLooks(Look a, Look b, float t)
{
   return Look(mix(a.color, b.color, t), mix(a.roughness, b.roughness, t), mix(a.metallic, b.metallic, t), mix(a.emission, b.emission, t),
               mix(a.transmission, b.transmission, t), mix(a.sheen, b.sheen, t), mix(a.sheen_color, b.sheen_color, t));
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
