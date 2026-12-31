// Helpers for material and mask nodes (library/materials, library/masks). Part of every generated scene,
// before the node code. map() is declared here and defined at the end of the scene code.
//
//   struct SurfaceInfo   what a material sees: world position, pattern position (the layer's space), world normal
//   struct Look          what a material returns: colour, roughness, metallic, emission, transmission
//                        (0 opaque .. 1 clear; light passing through is tinted by the colour)
//   float noise(vec3 p)                                   smooth value noise, 0..1, features about 1 unit apart
//   vec3 reliefLayout(vec3 p, float wrap, float radius, float period)   lays a repeating pattern out flat or round
//   float fbm(vec3 p)                                     four octaves of noise, 0..1
//   float surfaceCurvature(vec3 p, vec3 n, float width)   about +1 on a sharp outer edge, -1 in an inner corner,
//                                                         0 on flat faces; width in mm is how far an edge reaches
//   float surfaceOcclusion(vec3 p, vec3 n, float reach)   0 in the open, towards 1 in cavities narrower than reach (mm)
//   SURFACE_LOOP_ZERO                                     0, but not known to the compiler: start a long loop from it
//                                                         (for (int i = SURFACE_LOOP_ZERO; ...)) and the loop is not
//                                                         unrolled, which keeps big shaders quick to build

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

// How far a see-through look is frosted: 0 lets you look through it, 1 only lets light through, spread out in all
// directions, like thin shell, paper or milk glass. Rough glass up to 0.35 stays clear; a see-through look with a metallic
// gloss (nacre) is always frosted, however smooth it is.
float frosted(float roughness, float metallic)
{
   return max(smoothstep(0.35, 0.55, roughness), smoothstep(0.0, 0.1, metallic));
}

float map(vec3 p);

// surface_slot_count (shaders/surfacetracking.glsl) is never negative, but changes while the scene runs
#define SURFACE_LOOP_ZERO min(surface_slot_count, 0)

// set by the renderer before it asks mapSurface() for the look at a hit point
vec3 surface_normal = vec3(0.0, 0.0, 1.0);
vec3 surface_world = vec3(0.0);
// the direction the surface is looked at along, for looks that change with the angle (Mother of Pearl)
vec3 surface_ray = vec3(0.0, 0.0, -1.0);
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

// The way the relief of the pattern that was read last faces, unit length; zero for patterns that have no side of their
// own (noise). reliefLayout() sets it, and Pattern Displacement reads it to move only the side the pattern lies on.
vec3 relief_facing = vec3(0.0);

// Lays a repeating pattern out for a pattern node. wrap 0: seen from the top, 1: from the front, 2: from the side,
// 3: round the z axis, where a whole number of repeats (period mm wide) goes round a shape of this radius.
// Returns mm across, mm up and how much of the pattern shows: round, it ends before it closes in on the axis.
vec3 reliefLayout(vec3 p, float wrap, float radius, float period)
{
   if (wrap < 2.5)
   {
      relief_facing = wrap < 0.5 ? vec3(0.0, 0.0, 1.0) : (wrap < 1.5 ? vec3(0.0, -1.0, 0.0) : vec3(1.0, 0.0, 0.0));
      return vec3(wrap < 0.5 ? p.xy : (wrap < 1.5 ? p.xz : p.yz), 1.0);
   }
   relief_facing = vec3(p.xy / max(length(p.xy), 1.0e-6), 0.0);
   float repeats = max(floor(6.28318530718 * radius / period + 0.5), 1.0);
   float shown = clamp((length(p.xy) - 0.8 * radius) / (0.1 * radius), 0.0, 1.0);
   return vec3(atan(p.y, p.x) / 6.28318530718 * repeats * period, p.z, shown);
}

#ifdef SHADERTOY_EXPORT
// surfaceHash() at four corners of a cell at once
vec4 surfaceHashes(vec3 corner)
{
   vec4 x = fract((corner.x + vec4(0.0, 1.0, 0.0, 1.0)) * 0.3183099 + 0.1) * 17.0;
   vec4 y = fract((corner.y + vec4(0.0, 0.0, 1.0, 1.0)) * 0.3183099 + 0.1) * 17.0;
   float z = fract(corner.z * 0.3183099 + 0.1) * 17.0;
   return fract(x * y * z * (x + y + z));
}

float noise(vec3 p)
{
   vec3 i = floor(p);
   vec3 f = fract(p);
   f = f * f * (3.0 - 2.0 * f);
   vec4 near = surfaceHashes(i);
   vec4 far = surfaceHashes(i + vec3(0.0, 0.0, 1.0));
   return mix(
      mix(mix(near.x, near.y, f.x), mix(near.z, near.w, f.x), f.y),
      mix(mix(far.x, far.y, f.x), mix(far.z, far.w, f.x), f.y),
      f.z
   );
}
#else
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
#endif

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

#ifdef SHADERTOY_EXPORT
// eight directions, the corners of a tetrahedron each followed by its opposite, for i below 8
vec3 surroundingDirection(int i)
{
   int corner = i >> 1;
   vec3 direction = 2.0 * vec3(((corner + 3) >> 1) & 1, (corner >> 1) & 1, corner & 1) - 1.0;
   return direction * (((i & 1) == 0) ? 0.5773503 : -0.5773503);
}

// What the distances around a surface point tell about the shape there, for features of one size (mm).
struct ShapeAround
{
   float slope;        // how fast the distance grows off the surface: 1 for a true distance, less where a modifier such as
                       // Pattern Displacement keeps it on the safe side; distances divided by it are true ones close by
   float curvature;    // see surfaceCurvature()
   float occlusion;    // see surfaceOcclusion()
   float true_occlusion;  // the same from true distances
   float sum;          // while measuring: of the distances around the point
};

// They come one after another: the two sides of the surface, the point itself, eight directions around it and five heights.
const int SHAPE_AROUND_POINTS = 16;
const int SHAPE_CURVATURE_POINTS = 11;

float shapeAroundHeight(float size, int i)
{
   return size * float(i - SHAPE_CURVATURE_POINTS + 1) / 5.0;
}

vec3 shapeAroundPoint(vec3 p, vec3 n, float size, int i)
{
   if (i < 3)
   {
      return p + n * ((i == 2) ? 0.0 : ((i == 0) ? 0.02 : -0.02) * size);
   }
   return p + ((i < SHAPE_CURVATURE_POINTS) ? (surroundingDirection(i - 3) * size) : (n * shapeAroundHeight(size, i)));
}

void addToShapeAround(inout ShapeAround shape, float size, int i, float d)
{
   if (i == 0)
   {
      shape = ShapeAround(d, 0.0, 0.0, 0.0, 0.0);
   }
   else if (i == 1)
   {
      shape.slope = clamp((shape.slope - d) / (0.04 * size), 0.05, 1.0);
   }
   else if (i == 2)
   {
      shape.sum = -8.0 * d;
   }
   else if (i < SHAPE_CURVATURE_POINTS)
   {
      shape.sum += d;
      shape.curvature = clamp(0.5 * shape.sum / size, -1.0, 1.0);
   }
   else
   {
      float height = shapeAroundHeight(size, i);
      shape.occlusion += clamp((height - d) / height, 0.0, 1.0) / 5.0;
      shape.true_occlusion += clamp((height - d / shape.slope) / height, 0.0, 1.0) / 5.0;
   }
}

// p must be the surface point the look is for and n its normal. The occlusion is left out unless cavities is set.
#ifdef SHAPE_SIZE_COUNT
// the renderer has measured all sizes that the looks of the scene ask about (SHAPE_SIZES) before it asks for the look
ShapeAround shapes_around[SHAPE_SIZE_COUNT];

ShapeAround shapeAround(vec3 p, vec3 n, float size, bool cavities)
{
   int found = 0;
   for (int i = 1; i < SHAPE_SIZE_COUNT; i++)
   {
      found = (SHAPE_SIZES[i] == size) ? i : found;
   }
   return shapes_around[found];
}

float surfaceCurvature(vec3 p, vec3 n, float width)
{
   return shapeAround(p, n, width, false).curvature;
}

float surfaceOcclusion(vec3 p, vec3 n, float reach)
{
   return shapeAround(p, n, reach, true).occlusion;
}
#else
ShapeAround shapeAround(vec3 p, vec3 n, float size, bool cavities)
{
   ShapeAround shape = ShapeAround(1.0, 0.0, 0.0, 0.0, 0.0);
   int points = cavities ? SHAPE_AROUND_POINTS : SHAPE_CURVATURE_POINTS;
   // one loop with a single call of map(): each further one would put the whole scene into the shader once more
   for (int i = SURFACE_LOOP_ZERO; i < points; i++)
   {
      addToShapeAround(shape, size, i, map(shapeAroundPoint(p, n, size, i)));
   }
   return shape;
}

float surfaceCurvature(vec3 p, vec3 n, float width)
{
   // A flat face's distance is linear, so samples around p average to the distance at p. Near an outer edge
   // the samples beyond it read larger, near an inner corner smaller.
   float centre = 0.0;
   float sum = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i <= 8; i++)
   {
      bool around = i < 8;
      float d = map(around ? (p + surroundingDirection(i) * width) : p);
      sum += around ? d : 0.0;
      centre = d;
   }
   return clamp(4.0 * (sum / 8.0 - centre) / width, -1.0, 1.0);
}

float surfaceOcclusion(vec3 p, vec3 n, float reach)
{
   float occlusion = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 5; i++)
   {
      float h = reach * float(i + 1) / 5.0;
      occlusion += clamp((h - map(p + n * h)) / h, 0.0, 1.0);
   }
   return occlusion / 5.0;
}
#endif
#else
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
#endif
