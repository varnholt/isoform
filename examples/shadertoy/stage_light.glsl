// Made with isoform 0.4.0, a signed distance field modeler.
// Units are millimetres and Z points up.
// Drag with the mouse to orbit the camera.
// The scene is animated: it plays with iTime and loops.
// Paste this into the Image tab of a new Shadertoy.
// Note: light "Stage spot" stays where it is at the shown time: moving lights are not exported

struct Surface
{
   float distance;
   vec3 color;
   float roughness;
   float metallic;
   vec3 emission;
   float transmission;
   float object_id;
};

// Helpers for material and mask nodes (library/materials, library/masks). Part of every generated scene,
// before the node code. map() is declared here and defined at the end of the scene code.
//
//   struct SurfaceInfo   what a material sees: world position, pattern position (the layer's space), world normal
//   struct Look          what a material returns: colour, roughness, metallic, emission, transmission
//                        (0 opaque .. 1 clear; light passing through is tinted by the colour)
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

// set by the renderer before it asks mapSurface() for the look at a hit point
vec3 surface_normal = vec3(0.0, 0.0, 1.0);
vec3 surface_world = vec3(0.0);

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

// Shared distance helpers for nodes (library/primitives, modifiers, profiles, materials, masks). Part of every
// generated scene, after shaders/surface.glsl and before the node code. Node helpers must not reuse these names.
//
//   float sdRoundBox2(vec2 p, vec2 b, float r)             rounded rectangle: half size b, corner radius r
//   float sdCross2(vec2 p, float L, float W, float r)      cross of a long bar L and a short bar W
//   float sdEllipsoid(vec3 p, vec3 r)                      ellipsoid with radii r
//   float sdSegment2(vec2 p, vec2 a, vec2 b)               distance to the line segment from a to b
//   float extrudeRound(float d2, float w, float a0, float a1, float r)
//                                                          extrude a 2D distance d2 between a0 and a1 along w,
//                                                          with edge rounding r (r = 0 for sharp edges)
//   float smin(float a, float b, float k)                  smooth minimum (blend radius k)
//   float smax(float a, float b, float k)                  smooth maximum (blend radius k)

float sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdCross2(vec2 p, float L, float W, float r)
{
   return min(sdRoundBox2(p, vec2(L, W), r), sdRoundBox2(p, vec2(W, L), r));
}

float sdEllipsoid(vec3 p, vec3 r)
{
   float k0 = length(p / r);
   float k1 = length(p / (r * r));
   return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

float sdSegment2(vec2 p, vec2 a, vec2 b)
{
   vec2 pa = p - a;
   vec2 ba = b - a;
   float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
   return length(pa - ba * h);
}

float extrudeRound(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float smin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}

float smax(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + h * h * k * 0.25;
}

const int SURFACE_SLOTS = 8;
bool surface_tracking = false;
int surface_slot_count = 0;
int surface_slot_id[SURFACE_SLOTS];
int surface_slot_look[SURFACE_SLOTS];
int surface_slot_look_base[SURFACE_SLOTS];
float surface_slot_weight[SURFACE_SLOTS];
vec3 surface_slot_point[SURFACE_SLOTS];
float surface_slot_shape[SURFACE_SLOTS];
float surface_id = -1.0;  // the pick id of what was evaluated last

void trackShape(int id, int look, int look_base, vec3 q, float shape_d)
{
   surface_id = float(id);
   // more shapes than slots at one point is not expected; the last one is overwritten
   int i = min(surface_slot_count, SURFACE_SLOTS - 1);
   surface_slot_id[i] = id;
   surface_slot_look[i] = look;
   surface_slot_look_base[i] = look_base;
   surface_slot_weight[i] = 1.0;
   surface_slot_point[i] = q;
   surface_slot_shape[i] = shape_d;
   surface_slot_count = i + 1;
}

// folds a member (records from start on, distance b) into what came before it (records from first on, distance a):
// the member's look shows by weight w; the id follows the closer surface, so clicking a cut face selects the cutter
float trackMember(int first, int start, float a, float b, float w, float id_a)
{
   float id = (abs(b) < abs(a)) ? surface_id : id_a;
   int n = first;
   for (int i = first; i < surface_slot_count; i++)
   {
      float weight = surface_slot_weight[i] * ((i < start) ? (1.0 - w) : w);
      if (weight > 0.0)
      {
         surface_slot_id[n] = surface_slot_id[i];
         surface_slot_look[n] = surface_slot_look[i];
         surface_slot_look_base[n] = surface_slot_look_base[i];
         surface_slot_weight[n] = weight;
         surface_slot_point[n] = surface_slot_point[i];
         surface_slot_shape[n] = surface_slot_shape[i];
         n++;
      }
   }
   surface_slot_count = n;
   return id;
}

vec3 world_point;

float boxDistance(vec3 p, vec3 lo, vec3 hi)
{
   return length(max(max(lo - p, p - hi), 0.0));
}

mat3 jointRotation(vec3 degrees)
{
   vec3 r = radians(degrees);
   vec3 c = cos(r);
   vec3 s = sin(r);
   mat3 x = mat3(1.0, 0.0, 0.0, 0.0, c.x, s.x, 0.0, -s.x, c.x);
   mat3 y = mat3(c.y, 0.0, -s.y, 0.0, 1.0, 0.0, s.y, 0.0, c.y);
   mat3 z = mat3(c.z, s.z, 0.0, -s.z, c.z, 0.0, 0.0, 0.0, 1.0);
   return z * y * x;
}

mat4 inverseTransform(vec3 position, vec3 degrees, vec3 scale)
{
   mat3 linear = mat3(1.0 / scale.x, 0.0, 0.0, 0.0, 1.0 / scale.y, 0.0, 0.0, 0.0, 1.0 / scale.z) * transpose(jointRotation(degrees));
   return mat4(vec4(linear[0], 0.0), vec4(linear[1], 0.0), vec4(linear[2], 0.0), vec4(-(linear * position), 1.0));
}

// object 2, material.1.mask.bottom
vec3 track_3(float t)
{
   if (t <= 0.0) return vec3(2.0, 0.0, 0.0);
   if (t < 2.0) return mix(vec3(2.0, 0.0, 0.0), vec3(26.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 0.0) / 2.0));
   if (t < 4.0) return mix(vec3(26.0, 0.0, 0.0), vec3(2.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 2.0) / 2.0));
   return vec3(2.0, 0.0, 0.0);
}

// object 2, material.1.mask.top
vec3 track_4(float t)
{
   if (t <= 0.0) return vec3(6.0, 0.0, 0.0);
   if (t < 2.0) return mix(vec3(6.0, 0.0, 0.0), vec3(32.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 0.0) / 2.0));
   if (t < 4.0) return mix(vec3(32.0, 0.0, 0.0), vec3(6.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 2.0) / 2.0));
   return vec3(6.0, 0.0, 0.0);
}

// object 3, light.intensity
vec3 track_2(float t)
{
   if (t <= 0.0) return vec3(4.0, 0.0, 0.0);
   if (t < 2.0) return mix(vec3(4.0, 0.0, 0.0), vec3(1.6, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 0.0) / 2.0));
   if (t < 4.0) return mix(vec3(1.6, 0.0, 0.0), vec3(4.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 2.0) / 2.0));
   return vec3(4.0, 0.0, 0.0);
}

// object 3, light.hotspot
vec3 track_0(float t)
{
   if (t <= 0.0) return vec3(6.0, 0.0, 0.0);
   if (t < 2.0) return mix(vec3(6.0, 0.0, 0.0), vec3(22.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 0.0) / 2.0));
   if (t < 4.0) return mix(vec3(22.0, 0.0, 0.0), vec3(6.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 2.0) / 2.0));
   return vec3(6.0, 0.0, 0.0);
}

// object 3, light.falloff
vec3 track_1(float t)
{
   if (t <= 0.0) return vec3(10.0, 0.0, 0.0);
   if (t < 2.0) return mix(vec3(10.0, 0.0, 0.0), vec3(32.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 0.0) / 2.0));
   if (t < 4.0) return mix(vec3(32.0, 0.0, 0.0), vec3(10.0, 0.0, 0.0), smoothstep(0.0, 1.0, (t - 2.0) / 2.0));
   return vec3(10.0, 0.0, 0.0);
}

vec3 anim_3;
vec3 anim_4;
vec3 anim_2;
vec3 anim_0;
vec3 anim_1;

void animateLights();

void animateScene(float t)
{
   anim_3 = track_3(t);
   anim_4 = track_4(t);
   anim_2 = track_2(t);
   anim_0 = track_0(t);
   anim_1 = track_1(t);
   animateLights();
}

// material basic
Look mat_basic_material(SurfaceInfo info, vec3 color, float roughness, float metallic)
{
   return materialLook(color, roughness, metallic, vec3(0.0), 0.0);
}

// primitive cylinder
float prim_cylinder_sdf(vec3 p, float radius, float height)
{
   // pivot at the centre of the base, as in 3ds Max
   vec2 d = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}

// mask height
float mask_height_mask(SurfaceInfo info, float bottom, float top)
{
   // 0 at or below the first height, 1 at or above the second, world Z
   return smoothstep(bottom, top, info.position.z);
}

// material metal
Look mat_metal_material(SurfaceInfo info, vec3 color, float roughness, float brushing)
{
   // streaks along the shape's X axis: noise stretched long in X, fine across it
   float streak = noise(info.local * vec3(0.05, 3.0, 3.0));
   float r = clamp(roughness + brushing * 0.25 * (streak - 0.5), 0.0, 1.0);
   return materialLook(color * (1.0 - 0.15 * brushing * streak), r, 1.0, vec3(0.0), 0.0);
}

// material rust
Look mat_rust_material(SurfaceInfo info, vec3 light, vec3 dark, float scale)
{
   float t = fbm(info.local / scale);
   return materialLook(mix(dark, light, smoothstep(0.3, 0.7, t)), 0.95, 0.0, vec3(0.0), 0.0);
}

// primitive sphere
float prim_sphere_sdf(vec3 p, float radius, float hemisphere, int base_to_pivot)
{
   // Hemisphere 0 is the whole sphere, 0.5 cuts it at the equator and keeps the top, as in 3ds Max.
   float cut = radius * (2.0 * hemisphere - 1.0);
   if (base_to_pivot != 0)
   {
      // the lowest point of what is left sits on the pivot
      p.z += (hemisphere > 0.0) ? cut : -radius;
   }
   if (hemisphere <= 0.0)
   {
      return length(p) - radius;
   }
   // iq's cut sphere, keeping the part above the cut
   float w = sqrt(max(radius * radius - cut * cut, 0.0));
   vec2 q = vec2(length(p.xy), p.z);
   float s = max((cut - radius) * q.x * q.x + w * w * (cut + radius - 2.0 * q.y), cut * q.x - w * q.y);
   return (s < 0.0) ? (length(q) - radius) : ((q.x < w) ? (cut - q.y) : length(q - vec2(w, cut)));
}

// operation union
float op_union_combine(float a, float b)
{
   return min(a, b);
}

struct SceneLight
{
   int type;
   vec3 position;
   vec3 direction;
   vec3 color;
   float intensity;
   float range;
   float cos_hotspot;
   float cos_falloff;
   float softness;
   bool cast_shadows;
};

const int SCENE_LIGHT_COUNT = 2;
SceneLight SCENE_LIGHTS[2] = SceneLight[2](
   SceneLight(2, vec3(0.0, 0.0, 90.0), vec3(0.0, 0.0, -1.0), vec3(1.0, 0.85, 0.6), 3.0, 400.0, 0.994521916, 0.978147626, 6.0, true),
   SceneLight(0, vec3(0.0, 0.0, 100.0), vec3(0.171010062, -0.469846308, -0.866025388), vec3(0.35, 0.4, 0.55), 0.25, 400.0, 0.866025388, 0.707106769, 8.0, false)
);

void animateLights()
{
   SCENE_LIGHTS[0].intensity = max(anim_2.x, 0.0);
   {
      float hotspot = clamp(anim_0.x, 0.0, 89.0);
      float falloff = clamp(anim_1.x, hotspot + 0.1, 89.9);
      SCENE_LIGHTS[0].cos_hotspot = cos(radians(hotspot));
      SCENE_LIGHTS[0].cos_falloff = cos(radians(falloff));
   }
}

SceneLight sceneLight(int i)
{
   return SCENE_LIGHTS[i];
}

float shape_7e8e3bf5bf(vec3 p, int b, int id, int look, int look_base)
{
   vec3 q0 = p - vec3(0.0, -0.0, 16.0);
   float d = prim_sphere_sdf(q0, 14.0, 0.0, 0);
   if (surface_tracking) trackShape(id, look, look_base, q0, d);
   return d;
}

float shape_a7788dd9f0(vec3 p, int b, int id, int look, int look_base)
{
   vec3 q0 = p;
   float d = prim_cylinder_sdf(q0, 34.0, 4.0);
   if (surface_tracking) trackShape(id, look, look_base, q0, d);
   return d;
}

Look look_06cd8d78ef(vec3 q, float shape_d, int b)
{
   SurfaceInfo world_info = SurfaceInfo(surface_world, surface_world, surface_normal);
   Look look = mat_metal_material(world_info, vec3(0.8, 0.8, 0.82), 0.25, 0.3);
   if (abs(shape_d) < 8.0)
   {
      look = mixLooks(look, mat_rust_material(world_info, vec3(0.6, 0.27, 0.09), vec3(0.25, 0.1, 0.04), 3.0), clamp((1.0 - mask_height_mask(world_info, anim_3.x, anim_4.x)), 0.0, 1.0) * 1.0);
   }
   return look;
}

Look look_b32148455f(vec3 q, float shape_d, int b)
{
   SurfaceInfo info = SurfaceInfo(surface_world, q, surface_normal);
   Look look = mat_basic_material(info, vec3(0.75, 0.75, 0.72), 0.7, 0.0);
   return look;
}

float obj_0(vec3 p)
{
   vec3 q0 = p;
   int first = surface_slot_count;
   surface_id = -1.0;
   float d = shape_a7788dd9f0(q0, 0, 1, 1, 0);
   float id = surface_id;
   float c2;
   {
      int start2 = surface_slot_count;
      c2 = shape_7e8e3bf5bf(q0, 0, 2, 0, 0);
      if (surface_tracking)
      {
         id = trackMember(first, start2, d, c2, ((c2 < d) ? 1.0 : 0.0), id);
      }
   }
   d = op_union_combine(d, c2);
   surface_id = id;
   return d;
}

float map(vec3 p)
{
   world_point = p;
   return obj_0(p);
}

Look lookOf(int look, int b, vec3 q, float shape_d)
{
   switch (look)
   {
      case 0:
         return look_06cd8d78ef(q, shape_d, b);
      case 1:
         return look_b32148455f(q, shape_d, b);
   }
   return Look(vec3(0.75, 0.75, 0.78), 0.45, 0.0, vec3(0.0), 0.0);
}

float transmissionOf(int look, int b, vec3 q, float shape_d)
{
   return 0.0;
}

float trackSurfaces(vec3 p)
{
   world_point = p;
   surface_world = p;
   surface_tracking = true;
   surface_slot_count = 0;
   float d = obj_0(p);
   surface_tracking = false;
   return d;
}

Surface trackedSurface(float d)
{
   Surface s = Surface(d, vec3(0.0), 0.0, 0.0, vec3(0.0), 0.0, surface_id);
   float total = 0.0;
   for (int i = 0; i < surface_slot_count; i++)
   {
      float w = surface_slot_weight[i];
      Look look = lookOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], surface_slot_shape[i]);
      s.color += w * look.color;
      s.roughness += w * look.roughness;
      s.metallic += w * look.metallic;
      s.emission += w * look.emission;
      s.transmission += w * look.transmission;
      total += w;
   }
   if (total <= 0.0)
   {
      s.roughness = 1.0;
      return s;
   }
   s.color /= total;
   s.roughness /= total;
   s.metallic /= total;
   s.emission /= total;
   s.transmission /= total;
   return s;
}

Surface mapSurface(vec3 p)
{
   return trackedSurface(trackSurfaces(p));
}

float mapTransmission(vec3 p)
{
   trackSurfaces(p);
   float transmission = 0.0;
   float total = 0.0;
   for (int i = 0; i < surface_slot_count; i++)
   {
      float w = surface_slot_weight[i];
      transmission += w * transmissionOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], surface_slot_shape[i]);
      total += w;
   }
   return (total > 0.0) ? transmission / total : 0.0;
}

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

float shadowDistance(vec3 p, out bool measured)
{
   measured = true;
   return map(p);
}

float occlusionDistance(vec3 p)
{
   return map(p);
}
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
// how much coarser than RAYMARCH_HIT_FRACTION a march may stop: an image drawn at a fraction of the resolution has
// pixels that many times wider, so it needs no finer hits
float hit_coarseness = 1.0;

float hitTolerance(float t)
{
   return max(RAYMARCH_MIN_HIT, RAYMARCH_HIT_FRACTION * hit_coarseness * min(t, ray_precision_limit));
}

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
   float e = max(0.0005 * min(t, ray_precision_limit), 0.001);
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

// where a shadow ray starts: off the surface by more than the stored field may be wrong when it reads only that
float shadowStart(float hit_tolerance)
{
   float start = max(0.05, 4.0 * hit_tolerance);
#ifdef BAKED_DISTANCE
   if (bakeEnabled())
   {
      start = max(start, 2.0 * bake_limits.y);
   }
#endif
   return start;
}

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

float softShadow(vec3 ro, vec3 rd, float t_min, float t_max, float sharpness)
{
   // iq's soft shadow: the closest miss along the ray decides the penumbra. Glass lets part of the light through,
   // and the penumbra gathered while approaching it is dropped, so it casts a lighter shadow without dark rims.
   // The march up to the next glass surface is a loop of its own that only calls map(): with the material lookup
   // inside it, every step paid for the code of the whole surface function.
   // sharpness is how far away the light is over how large it is: a big or near lamp gives a small value and a
   // wide, soft penumbra (see shadowSharpness).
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
         float h = shadowDistance(ro + rd * t, measured);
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
         t += clamp(h, 0.05, 20.0);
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

// a studio sweep from the colour straight below to the colour straight above
vec3 backdrop(vec3 rd, vec3 below, vec3 above)
{
   float up = clamp(rd.z * 0.5 + 0.5, 0.0, 1.0);
   float sweep = pow(up, 1.6);
   return mix(below, above, sweep);
}

vec3 background(vec3 rd)
{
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

// shared lighting for full and draft shading: the scene lights plus the studio environment
vec3 lightModel(vec3 p, vec3 n, vec3 rd, Surface s, bool draft, float hit_tolerance)
{
   vec3 v = -rd;
   float ndv = max(dot(n, v), 0.0);
   float roughness = clamp(s.roughness, 0.02, 1.0);
   vec3 f0 = mix(vec3(0.04), s.color, s.metallic);
   vec3 albedo = s.color * (1.0 - s.metallic) * (1.0 - s.transmission);
   float ao = draft ? 1.0 : ambientOcclusion(p, n);

   vec3 color = vec3(0.0);
   if (SCENE_LIGHT_COUNT == 0)
   {
      // a scene without lights: the studio key and fill, as before scene lights existed
      float key_ndl = max(dot(n, DEFAULT_KEY_DIRECTION), 0.0);
      if (key_ndl > 0.0)
      {
         float shadow = draft ? 1.0 : softShadow(p + n * 0.01, DEFAULT_KEY_DIRECTION, shadowStart(hit_tolerance), 1000.0, 10.0);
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
            shadow = softShadow(p + n * 0.01, to_light, shadowStart(hit_tolerance), far, shadowSharpness(light, distance));
         }
         color += brdfLight(n, v, to_light, f0, albedo, roughness, ndv, ndl) * light.color * light.intensity * attenuation * shadow;
      }
   }
   // environment: diffuse irradiance from the dome and a blurred studio reflection for the specular part
   vec3 irradiance = mix(vec3(0.10, 0.11, 0.13), vec3(0.36, 0.40, 0.47), clamp(0.5 + 0.5 * n.z, 0.0, 1.0));
   color += albedo * irradiance * ao * ambientLight();
   vec3 reflection = studioEnvironment(reflect(rd, n), roughness);
   // Grazing reflections are capped and rough surfaces reflect less of the studio, so a matte body keeps
   // the shading the lights give it instead of turning into a flat grey sheen.
   vec3 fresnel_env = f0 + (max(vec3(mix(1.0, 0.35, roughness)), f0) - f0) * pow(clamp(1.0 - ndv, 0.0, 1.0), 5.0);
   color += reflection * fresnel_env * ao * mix(1.0, 0.18, roughness);
   return color + s.emission;
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s, float hit_tolerance)
{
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
      if (draft)
      {
         color += behind * (1.0 - 0.85 * s.transmission) * shadeDraft(rd, n, s);
      }
      else
      {
         color += behind * shadeSurface(ro + rd * t, n, rd, s, hitTolerance(t));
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
      s = mapSurface(p);
      if (missed && s.transmission > 0.0)
      {
         break;
      }
   }
   return color;
}

vec3 toDisplay(vec3 linear)
{
   // ACES-style filmic curve (Narkowicz fit): a long shoulder keeps highlights from clipping while the
   // toe holds the shadows dark, which reads as studio light rather than a flat grey wash.
   vec3 x = max(linear, vec3(0.0)) * 0.85;
   vec3 mapped = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
   return pow(mapped, vec3(1.0 / 2.2));
}

const vec3 CAMERA_TARGET = vec3(0.0, 0.0, 14.0);
const float CAMERA_DISTANCE = 125.078;
const float CAMERA_YAW_DEGREES = 35.0;
const float CAMERA_PITCH_DEGREES = 25.0;
const float RAY_LENGTH = 1000.62;
const bool ORBIT_WITH_MOUSE = true;
const bool AUTO_ROTATE = false;
const bool GROUND_SHADOW = true;
const int ANTIALIASING = 1;
const float ANIMATION_DURATION = 4.0;  // seconds
const bool ANIMATION_LOOP = true;

const float GRID_SPACING = 10.0;  // millimetres, like the lines of a print bed
const float LENS_ZOOM = 2.0;      // 2.0 is roughly a 53 degree vertical field of view

vec3 cameraPosition()
{
   float yaw = radians(CAMERA_YAW_DEGREES);
   float pitch = radians(CAMERA_PITCH_DEGREES);
   if (ORBIT_WITH_MOUSE && ((iMouse.x > 0.0) || (iMouse.y > 0.0)))
   {
      // the centre of the image keeps the exported view; dragging sideways turns, up and down tilts
      yaw += (iMouse.x / iResolution.x - 0.5) * 6.2831853;
      pitch += (iMouse.y / iResolution.y - 0.5) * 3.1415927;
   }
   // straight up or down the camera has no sideways direction
   pitch = clamp(pitch, -1.45, 1.45);
   if (AUTO_ROTATE)
   {
      yaw += 0.3 * iTime;
   }
   // yaw 0 looks from -Y towards +Y, like a front view; Z is up
   return CAMERA_TARGET + CAMERA_DISTANCE * vec3(sin(yaw) * cos(pitch), -cos(yaw) * cos(pitch), sin(pitch));
}

vec3 shadeFloor(vec3 p, vec3 rd, float t, float pixel_angle)
{
   float shadow = softShadow(p + vec3(0.0, 0.0, 0.01), lightKeyDirection(), 0.05, RAY_LENGTH, 10.0);
   float occlusion = ambientOcclusion(p, vec3(0.0, 0.0, 1.0));

   // lines fade out where a pixel covers a good part of a grid cell, so the distance does not flicker
   float footprint = t * pixel_angle;
   vec2 to_line = abs(fract(p.xy / GRID_SPACING + 0.5) - 0.5) * GRID_SPACING;
   float line = 1.0 - smoothstep(0.0, footprint, min(to_line.x, to_line.y));
   line *= 1.0 - smoothstep(0.05, 0.3, footprint / GRID_SPACING);

   vec3 albedo = mix(vec3(0.36), vec3(0.24), line);
   vec3 color = albedo * (max(lightKeyDirection().z, 0.0) * shadow * vec3(1.0, 0.96, 0.9) * 1.6 + vec3(0.32, 0.36, 0.42)) * occlusion;
   float haze = 1.0 - exp(-2.0 * t / RAY_LENGTH);
   return mix(color, background(rd), haze);
}

vec3 renderRay(vec3 ro, vec3 rd, float pixel_angle)
{
   float t_floor = -1.0;
   if (GROUND_SHADOW && (ro.z > 0.0) && (rd.z < 0.0))
   {
      t_floor = -ro.z / rd.z;
   }
   float t_far = (t_floor > 0.0) ? min(t_floor, RAY_LENGTH) : RAY_LENGTH;
   float t = raymarch(ro, rd, 0.0, t_far);
   if (t > 0.0)
   {
      vec3 p = ro + rd * t;
      surface_normal = sceneNormal(p, t);
      vec3 behind;
      vec3 color = shadeHit(ro, rd, t, t_far, surface_normal, mapSurface(p), behind, false);
      return color + behind * ((t_floor > 0.0) ? shadeFloor(ro + rd * t_floor, rd, t_floor, pixel_angle) : background(rd));
   }
   if (t_floor > 0.0)
   {
      return shadeFloor(ro + rd * t_floor, rd, t_floor, pixel_angle);
   }
   return background(rd);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
   animateScene(ANIMATION_LOOP ? mod(iTime, ANIMATION_DURATION) : min(iTime, ANIMATION_DURATION));
   vec3 ro = cameraPosition();
   vec3 forward = normalize(CAMERA_TARGET - ro);
   vec3 right = normalize(cross(forward, vec3(0.0, 0.0, 1.0)));
   vec3 up = cross(right, forward);
   float pixel_angle = 2.0 / (iResolution.y * LENS_ZOOM);

   vec3 color = vec3(0.0);
   for (int i = 0; i < ANTIALIASING; i++)
   {
      for (int j = 0; j < ANTIALIASING; j++)
      {
         vec2 offset = (vec2(float(i), float(j)) + 0.5) / float(ANTIALIASING) - 0.5;
         vec2 uv = (2.0 * (fragCoord + offset) - iResolution.xy) / iResolution.y;
         vec3 rd = normalize(uv.x * right + uv.y * up + LENS_ZOOM * forward);
         color += renderRay(ro, rd, pixel_angle);
      }
   }
   color /= float(ANTIALIASING * ANTIALIASING);
   fragColor = vec4(toDisplay(color), 1.0);
}
