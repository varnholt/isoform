// Editor viewport: raymarches the scene, draws the ground grid on Z = 0 and writes the pick target.
// Comes after the generated scene code, shading.glsl and printcheck.glsl. World units are millimetres, Z is up.

// samples after the first are drawn only where they can still change the picture (see RefinementMask): the stencil
// test then skips the other pixels before they are shaded, which the shader's buffer writes would otherwise prevent
// (OpenGL 4.1 has neither the qualifier nor buffer writes, so the test comes early there anyway)
#ifndef ISOFORM_GL41
layout(early_fragment_tests) in;
#endif

layout(location = 0) out vec4 out_color;
// x: object id (-1 for none), y: distance along the ray in millimetres (-1 for none), z: 1 for glass,
// w: where the surface faces as the camera sees it (see packedDirection)
layout(location = 1) out vec4 out_pick;

uniform mat4 u_inverse_view_projection;
uniform vec2 u_resolution;
uniform int u_show_grid;
uniform float u_grid_spacing;
// the editor's backdrop and grid follow its colour theme (see ViewportColors); renders keep the defaults
uniform vec3 u_backdrop_below;
uniform vec3 u_backdrop_above;
uniform vec3 u_grid_minor_color;
uniform vec3 u_grid_major_color;
uniform int u_selected_id;
uniform int u_hovered_id;
uniform int u_draft;  // 1: quick shading while modelling (see shadeDraft)
uniform float u_hit_coarseness;  // see hit_coarseness
uniform vec2 u_jitter;  // offset of this sample from the pixel centre, in pixels; the samples are averaged
uniform int u_matcap;  // 1: MatCap display, every surface coloured from u_matcap_image by its normal (see matcapColor)
uniform int u_matcap_tint;  // 1: the MatCap is tinted with each surface's material colour
uniform mat3 u_view_rotation;  // world to view directions, for the MatCap lookup
layout(binding = 0) uniform sampler2D u_matcap_image;  // a lit ball seen straight on, sRGB
// 1: a smoothing sample after the first, which reuses the first sample's colours where it can (see reusedBackground)
uniform int u_reuse_first;
layout(binding = 1) uniform sampler2D u_first_color;  // the first sample's colour
layout(binding = 12) uniform sampler2D u_first_pick;  // the first sample's pick target
// 1: a smoothing sample shaded for the listed pixels only: the fragment at place i of the image, row by row, shades
// the pixel at place i of the list (see RefinementMask), and the pick target is not written
uniform int u_listed;
// OpenGL 4.1 makes no list (see RefinementMask), so u_listed stays 0 there
#ifndef ISOFORM_GL41
layout(std430, binding = 2) readonly buffer RefinementList
{
   uint refine_count;
   uint refine_unused[3];
   uint refine_pixels[];  // x in the low 16 bits, y in the high ones
};
#endif

// Counts the model's pixels whose shading came out NaN or infinite. Only a wrongly compiled program does that, and the
// GL reports nothing then, so the renderer reads this count to tell the user instead of showing a black model.
// OpenGL 4.1 has no buffer writes: the pixels are still marked, but not counted.
#ifndef ISOFORM_GL41
layout(std430, binding = 1) buffer ShadingFailures
{
   uint shading_failures;
};
#endif

const float NO_HIT = -1.0;

// WebGL 2 shades each pixel's first hit only, like draft mode: no glass, shadows, MatCap glass or print check. The full
// shading inlines the scene so many times that ANGLE cannot take it: SwiftShader's GPU process crashes, and Direct3D
// compiles for minutes.
#ifdef ISOFORM_WEBGL
#define FIRST_HIT_SHADING
#endif

#ifdef FIRST_HIT_SHADING
// The march to the first hit, the normal there and the surface's look, in one loop around a single map() call. Called
// one after the other, each would inline the whole scene. Returns the distance along the ray, or NO_HIT for a miss;
// n and surface are set on a hit.
float firstHit(vec3 ro, vec3 rd, float t_max, out vec3 n, out Surface surface)
{
   const int normal_samples = 4;  // the tetrahedron of sceneNormal()
   float t = 0.0;
   float e = 0.0;
   int stage = -1;  // -1 while marching, then each normal sample, then the look
   n = vec3(0.0);
   for (int i = 0; i < RAYMARCH_MAX_STEPS + normal_samples + 1; i++)
   {
      vec3 p = ro + rd * t;
      vec3 k = vec3(0.0);
      if (stage < 0)
      {
         if (i >= RAYMARCH_MAX_STEPS)
         {
            break;
         }
         float stored;
         if (storedMarchDistance(p, stored))
         {
            t += stored * RAYMARCH_STEP_SCALE;
            if (t > t_max)
            {
               break;
            }
            continue;
         }
      }
      else if (stage < normal_samples)
      {
         k = 2.0 * vec3(((stage + 3) >> 1) & 1, (stage >> 1) & 1, stage & 1) - 1.0;
      }
      else
      {
         // what trackSurfaces() does before it walks the scene
         n = normalize(n);
         surface_normal = n;
         surface_ray = rd;
         surface_world = p;
         surface_tracking = true;
         surface_slot_count = 0;
      }
      float d = map(p + k * e);
      if (stage >= normal_samples)
      {
         surface_tracking = false;
         surface = trackedSurface(d);
         return t;
      }
      if (stage >= 0)
      {
         n += k * d;
         stage++;
      }
      else if (abs(d) < hitTolerance(t))
      {
         stage = 0;
         e = max(0.0005 * ray_precision_scale * min(t, ray_precision_limit), 0.001);
      }
      else
      {
         t += d * RAYMARCH_STEP_SCALE;
         if (t > t_max)
         {
            break;
         }
      }
   }
   return NO_HIT;
}
#endif

// the heat maps' colour ramp, a display colour: blue at 0 over green and yellow to red at 1
vec3 heatColor(float x)
{
   return clamp(vec3(1.5 - abs(4.0 * x - 3.0), 1.5 - abs(4.0 * x - 2.0), 1.5 - abs(4.0 * x - 1.0)), 0.0, 1.0);
}

#ifdef COST_VIEW
uniform int u_cost_stage;  // -1: every evaluation; 0..3: one kind (see cost_stage)
uniform int u_cost_parts;  // 1: colour by parts computed instead of scene evaluations
uniform int u_cost_sample_spacing;  // every this many pixels in x and y adds to cost_per_part; 0 for none

// blue for one, red for 2^top_exponent or more, on a log scale
vec3 costColor(uint count, float top_exponent)
{
   return heatColor(clamp(log2(float(count) + 1.0) / top_exponent, 0.0, 1.0));
}
#endif

#ifdef SURFACE_CHECK
// The surface checker shows how patterns that follow a shape's surface coordinates (SurfaceCoordinates in
// shaders/surface.glsl) lie on it: a checker in millimetres of the pattern, tinted red where it is stretched and blue
// where it is squeezed, with the seams drawn as thin lines and a dot where each part's rows start. Every look of the
// scene code returns its shape's coordinates packed into the Surface instead of its colours
// (SceneCodeBuilder::surfaceCheckStatements): color = (around, along, part + 1), emission = (ring, part length, 0);
// roughness and metallic repeat ring and part length for tools that read the look on the CPU (SurfaceSampler).
uniform float u_surface_check_mm;  // the side of a checker square

const vec3 CHECK_LIGHT = vec3(0.9);
const vec3 CHECK_DARK = vec3(0.42);
const vec3 CHECK_NONE = vec3(0.3);  // surfaces whose shape gives no coordinates
const vec3 CHECK_SEAM_COLOR = vec3(1.0, 0.85, 0.1);
const vec3 CHECK_START_COLOR = vec3(0.1, 0.85, 0.3);
const float CHECK_START_DOT_PIXELS = 5.0;
const float CHECK_SEAM_PIXELS = 1.0;
const float CHECK_STRETCH_RED = 1.0;   // log2 of the scale that shows full red (half size) or blue (double size)
const float CHECK_STRETCH_START = 0.15;  // smaller scale changes than this (log2) show no tint
const float CHECK_STRETCH_FULL = 0.6;
const float CHECK_LIGHT_FLOOR = 0.45;  // the darkest a surface turned away from the eye gets

struct CheckSample
{
   bool has_coordinates;
   float part;
   float around;
   float along;
   float ring;
   float part_length;
};

CheckSample surfaceCheckSample(Surface s)
{
   return CheckSample(s.color.z > 0.5, s.color.z - 1.0, s.color.x, s.color.y, s.emission.x, s.emission.y);
}

// where the point lies on the pattern, in mm: around its row from the front, and along its part from the start ring
vec2 surfaceCheckTexture(CheckSample c)
{
   return vec2((c.around - 0.5) * c.ring, c.along);
}

// true when the coordinates jump between two samples a pixel apart: another part, or across the seam or a repeat
bool surfaceCheckSeam(CheckSample a, CheckSample b, float pixel_mm)
{
   float far_along = max(0.25 * a.part_length, 8.0 * pixel_mm);
   return (a.has_coordinates != b.has_coordinates) || (abs(a.part - b.part) > 0.5) || (abs(a.around - b.around) > 0.5) ||
          (abs(a.along - b.along) > far_along);
}

// log2 of how much more pattern area a square millimetre of surface holds: below 0 the pattern is stretched (drawn
// bigger than its own millimetres), above 0 squeezed. ds and dt are how the pattern moves over a millimetre of surface
// in two directions across. Patterns laid out round a part are slanted near its seam, which keeps their area; only a
// change of size counts, so the slant shows in the squares alone.
float surfaceCheckStretch(vec2 ds, vec2 dt)
{
   return 0.5 * log2(max(abs(ds.x * dt.y - ds.y * dt.x), 1e-12));
}

// the display colour of a surface point p with normal n, seen along rd; pixel_mm is how far apart pixels lie there
vec3 surfaceCheckColor(vec3 p, vec3 n, vec3 rd, float pixel_mm, Surface hit)
{
   float light = mix(CHECK_LIGHT_FLOOR, 1.0, abs(dot(n, rd)));
   CheckSample c = surfaceCheckSample(hit);
   if (!c.has_coordinates)
   {
      return CHECK_NONE * light;
   }
   // two more samples a pixel away across the surface tell how the pattern runs there
   vec3 s = normalize(cross(n, (abs(n.z) < 0.9) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
   vec3 t = cross(n, s);
   float step_mm = CHECK_SEAM_PIXELS * pixel_mm;
   CheckSample cs = surfaceCheckSample(mapSurface(p + s * step_mm));
   CheckSample ct = surfaceCheckSample(mapSurface(p + t * step_mm));
   if (surfaceCheckSeam(c, cs, pixel_mm) || surfaceCheckSeam(c, ct, pixel_mm))
   {
      return CHECK_SEAM_COLOR * light;
   }
   if (c.along < CHECK_START_DOT_PIXELS * pixel_mm)
   {
      return CHECK_START_COLOR * light;
   }
   vec2 here = surfaceCheckTexture(c);
   float stretch = surfaceCheckStretch((surfaceCheckTexture(cs) - here) / step_mm, (surfaceCheckTexture(ct) - here) / step_mm);
   ivec2 cell = ivec2(floor(here / max(u_surface_check_mm, 1e-3)));
   vec3 color = (((cell.x + cell.y) & 1) == 0) ? CHECK_LIGHT : CHECK_DARK;
   float tint = smoothstep(CHECK_STRETCH_START, CHECK_STRETCH_FULL, abs(stretch));
   vec3 heat = heatColor(0.5 - 0.5 * clamp(stretch / CHECK_STRETCH_RED, -1.0, 1.0));
   return color * mix(vec3(1.0), heat, tint) * light;
}
#endif

const float HOVER_BRIGHTEN = 0.12;
// MatCap glass: a faint shell of the MatCap with stronger rims, so the form reads and what lies behind shows through
const float MATCAP_GLASS_OPACITY = 0.22;
const int MATCAP_GLASS_LAYERS = 3;  // glass surfaces a MatCap ray passes; the one after that is drawn opaque
const vec3 SHADING_FAILURE_COLOR = vec3(1.0, 0.0, 1.0);  // marks the pixels counted in shading_failures

const float GRID_MAJOR_EVERY = 10.0;
const float GRID_MINOR_OPACITY = 0.22;
const float GRID_MAJOR_OPACITY = 0.6;
const vec3 AXIS_X_COLOR = vec3(0.86, 0.26, 0.26);
const vec3 AXIS_Y_COLOR = vec3(0.4, 0.78, 0.3);
const float AXIS_OPACITY = 0.9;
const float AXIS_WIDTH_PIXELS = 1.5;

// lines closer together than this many pixels per cell melt into a flat tint, so they fade out before that
const float GRID_DENSITY_FADE_START = 0.12;
const float GRID_DENSITY_FADE_END = 0.4;

// distance fade: the grid ends this many major cells away, or this many camera heights, whichever is further
const float GRID_FADE_MAJOR_CELLS = 40.0;
const float GRID_FADE_CAMERA_HEIGHTS = 25.0;
const float GRID_FADE_START_FRACTION = 0.4;

// returns line coverage (0..1) of a grid with the given spacing at a ground point, about one pixel wide; footprint is
// how far the ground point moves from one pixel to the next, as fwidth gives it
float gridLines(vec2 ground, vec2 footprint, float spacing)
{
   vec2 cell = ground / spacing;
   vec2 cell_per_pixel = max(footprint / spacing, vec2(1e-6));
   vec2 pixels_to_line = abs(fract(cell - 0.5) - 0.5) / cell_per_pixel;
   float line = 1.0 - min(min(pixels_to_line.x, pixels_to_line.y), 1.0);
   float density_fade = 1.0 - smoothstep(GRID_DENSITY_FADE_START, GRID_DENSITY_FADE_END, max(cell_per_pixel.x, cell_per_pixel.y));
   return line * density_fade;
}

// returns the coverage of an axis line where the given ground coordinate is zero
float axisLine(float coordinate, float footprint)
{
   float pixels_to_line = abs(coordinate) / max(footprint, 1e-6);
   return 1.0 - clamp(pixels_to_line - 0.5 * AXIS_WIDTH_PIXELS, 0.0, 1.0);
}

// how much of each grid layer covers a pixel, already faded with distance
struct GridCoverage
{
   float minor;
   float major;
   float axis_x;
   float axis_y;
};

// ground is the hit point of the ray on Z = 0, footprint how far it moves from one pixel to the next
GridCoverage gridCoverage(vec2 ground, vec2 footprint, float ground_distance, float camera_height)
{
   float fade_end = max(u_grid_spacing * GRID_MAJOR_EVERY * GRID_FADE_MAJOR_CELLS, camera_height * GRID_FADE_CAMERA_HEIGHTS);
   float fade = 1.0 - smoothstep(fade_end * GRID_FADE_START_FRACTION, fade_end, ground_distance);

   GridCoverage coverage;
   coverage.minor = gridLines(ground, footprint, u_grid_spacing) * GRID_MINOR_OPACITY * fade;
   coverage.major = gridLines(ground, footprint, u_grid_spacing * GRID_MAJOR_EVERY) * GRID_MAJOR_OPACITY * fade;
   coverage.axis_x = axisLine(ground.y, footprint.y) * AXIS_OPACITY * fade;
   coverage.axis_y = axisLine(ground.x, footprint.x) * AXIS_OPACITY * fade;
   return coverage;
}

// MatCap display, as in sculpting apps: the colour comes from a picture of a lit ball, looked up where the reflected
// view ray points, so lights, shadows and materials play no part and the form reads the same in every scene.
// Returns a display colour, already tone mapped by the picture itself.
vec3 matcapColor(vec3 rd, vec3 n, vec3 material_color)
{
   vec3 view_ray = u_view_rotation * rd;
   vec3 view_normal = u_view_rotation * n;
   // a perspective view sees the sides of a part at an angle; reflecting the view ray keeps them from smearing
   vec3 r = reflect(view_ray, view_normal);
   float m = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0));
   vec2 uv = r.xy / max(m, 1e-4) + 0.5;
   vec3 linear = texture(u_matcap_image, vec2(uv.x, 1.0 - uv.y)).rgb;
   if (u_matcap_tint != 0)
   {
      // keep the ball's light and dark, take the hue from the material; highlights stay white
      float brightness = dot(linear, vec3(0.2126, 0.7152, 0.0722));
      vec3 highlight = max(linear - vec3(0.75), vec3(0.0));
      linear = material_color * brightness * 2.0 + highlight;
   }
   return pow(clamp(linear, 0.0, 1.0), vec3(1.0 / 2.2));
}

// MatCap display with glass: a glass surface takes a faint layer of the MatCap, strongest at its rims, and the ray goes
// straight on (no bending) to whatever lies behind. Returns the display colour gathered; behind is how much of what
// the ray meets after the last surface (the background, the grid) still shows.
vec3 matcapSeeThrough(vec3 ro, vec3 rd, float t, float t_max, vec3 n, Surface s, out float behind)
{
   vec3 color = vec3(0.0);
   behind = 1.0;
   for (int layer = SHADING_ZERO; layer <= MATCAP_GLASS_LAYERS; layer++)
   {
      float opacity = 1.0;
      if ((layer < MATCAP_GLASS_LAYERS) && (s.transmission > 0.0))
      {
         float rim = pow(1.0 - clamp(abs(dot(n, rd)), 0.0, 1.0), 3.0);
         opacity = mix(1.0, mix(MATCAP_GLASS_OPACITY, 1.0, rim), clamp(s.transmission, 0.0, 1.0));
      }
      color += behind * opacity * matcapColor(rd, n, s.color);
      behind *= 1.0 - opacity;
      if (behind <= 0.0)
      {
         break;
      }
      COST_ENTER(3);
      float exit_t = passThrough(ro, rd, t, t_max);
      t = raymarch(ro, rd, exit_t, t_max);
      COST_LEAVE;
      // a pane and an opaque solid can share one negative interval: on a miss, look at the far boundary
      bool missed = t < 0.0;
      if (missed)
      {
         t = exit_t;
      }
      vec3 p = ro + rd * t;
      n = sceneNormal(p, t);
      s = mapSurface(p);
      if (missed && (s.transmission > 0.0))
      {
         break;
      }
   }
   return color;
}

// a unit vector as one whole number that a float holds exactly: folded to an octahedron, 12 bits for each of x and y
// (ViewportRenderer::seenSurfaces unfolds it)
float packedDirection(vec3 d)
{
   vec3 o = d / max(abs(d.x) + abs(d.y) + abs(d.z), 1e-9);
   vec2 folded = (o.z >= 0.0) ? o.xy : (1.0 - abs(o.yx)) * vec2((o.x >= 0.0) ? 1.0 : -1.0, (o.y >= 0.0) ? 1.0 : -1.0);
   vec2 steps = floor(clamp(folded * 0.5 + 0.5, 0.0, 1.0) * 4095.0 + 0.5);
   return steps.x * 4096.0 + steps.y;
}

// returns true when every component is a number; tests the exponent bits, which fast-math compilers cannot assume away
bool isFinite(vec3 v)
{
   const uint exponent = 0x7f800000u;
   uvec3 bits = floatBitsToUint(v) & exponent;
   return all(notEqual(bits, uvec3(exponent)));
}

// the ray through a point of the image, in pixels (pixel centres at .5), from the near plane to the far plane
void pixelRay(vec2 position, out vec3 ro, out vec3 rd, out float t_max)
{
   vec2 ndc = position / u_resolution * 2.0 - 1.0;
   vec4 near_point = u_inverse_view_projection * vec4(ndc, -1.0, 1.0);
   vec4 far_point = u_inverse_view_projection * vec4(ndc, 1.0, 1.0);
   ro = near_point.xyz / near_point.w;
   vec3 ray = far_point.xyz / far_point.w - ro;
   t_max = length(ray);
   rd = ray / t_max;
}

#if !defined(COST_VIEW) && !defined(GRID_ONLY)
// Where the first samples of this pixel and all its neighbours missed the model (the ground grid's lines), a shifted
// ray misses it too, unless it meets a detail thinner than a pixel, which unsmoothed edges of the mask (see
// RefinementMask) leave out anyway. Returns the colour of the neighbour nearest the shifted point, without marching.
bool reusedBackground(vec2 fragment, out vec3 color)
{
#ifdef SCENE_HAS_WATER
   return false;  // what lies past the model is water with waves on it, not a smooth backdrop
#endif
   if (u_reuse_first == 0)
   {
      return false;
   }
   ivec2 pixel = ivec2(fragment);
   ivec2 last = textureSize(u_first_pick, 0) - 1;
   vec2 position = fragment + u_jitter;
   float best = 1e30;
   for (int y = -1; y <= 1; y++)
   {
      for (int x = -1; x <= 1; x++)
      {
         ivec2 q = clamp(pixel + ivec2(x, y), ivec2(0), last);
         if (texelFetch(u_first_pick, q, 0).y > 0.0)
         {
            return false;
         }
         float distance = length(vec2(q) + 0.5 - position);
         if (distance < best)
         {
            best = distance;
            color = texelFetch(u_first_color, q, 0).rgb;
         }
      }
   }
   return true;
}
#endif

// how far apart the rays of neighbouring pixels lie at distance t along the ray through position, in mm
float pixelFootprint(vec2 position, float t)
{
   vec3 ro;
   vec3 rd;
   vec3 next_ro;
   vec3 next_rd;
   float t_max;
   pixelRay(position, ro, rd, t_max);
   pixelRay(position + vec2(1.0, 0.0), next_ro, next_rd, t_max);
   return length((next_ro + next_rd * t) - (ro + rd * t));
}

// the backdrop behind the model, in linear colour
vec3 viewportBackdrop(vec3 rd)
{
#ifdef SCENE_HAS_SKY
   if (u_matcap == 0)
   {
      return background(rd);
   }
#endif
   return backdrop(rd, u_backdrop_below, u_backdrop_above);
}

// blends the grid over a display colour
vec3 drawGrid(vec3 color, GridCoverage coverage)
{
   color = mix(color, u_grid_minor_color, coverage.minor);
   color = mix(color, u_grid_major_color, coverage.major);
   color = mix(color, AXIS_X_COLOR, coverage.axis_x);
   color = mix(color, AXIS_Y_COLOR, coverage.axis_y);
   return color;
}

// where the ray through a point of the image meets the ground, Z = 0
vec2 groundPoint(vec2 position)
{
   vec3 ro;
   vec3 rd;
   float t_max;
   pixelRay(position, ro, rd, t_max);
   float t_ground = (abs(rd.z) > 1e-9) ? (-ro.z / rd.z) : NO_HIT;
   return ro.xy + rd.xy * max(t_ground, 0.0);
}

#ifdef SCENE_HAS_WATER
// the colour of a ray that found lit at distance t (1e6 for nothing), with the water in front of it
vec3 throughWater(vec3 lit, vec3 ro, vec3 rd, float t_water, float t, float t_max, bool below)
{
   vec3 color = lit;
   if (t_water >= 0.0)
   {
#ifdef FIRST_HIT_SHADING
      color = tintByWater(lit, ro, rd, t_water, t - t_water);
#else
      color = (u_draft != 0) ? tintByWater(lit, ro, rd, t_water, t - t_water) : shadeWater(ro, rd, t_water, t_max, below);
#endif
   }
   if (below)
   {
      float way = (t_water >= 0.0) ? t_water : t;
      color = color * exp(-waterLoss() * way) + waterGlow(ro, rd, way);
   }
   return color;
}

// where a ray meets the water in front of the model; -1 where it does not, and in the MatCap display, which leaves it out
float waterInFront(vec2 position, vec3 ro, vec3 rd, float t, bool below)
{
   if (u_matcap != 0)
   {
      return -1.0;
   }
   water_detail = 0.0;
   float t_water = waterHit(ro, rd, 0.0, (t > 0.0) ? t : 1.0e6, below);
   if (t_water > 0.0)
   {
      // seen flat, a pixel covers a long stretch of the surface
      water_detail = pixelFootprint(position, t_water) / sqrt(max(abs(rd.z), 0.01));
   }
   enterWater(below ? ro.xy : (ro.xy + rd.xy * max(t_water, 0.0)));
   return t_water;
}
#endif

void main()
{
   // the pixel this fragment shades: its own, or the listed one (see u_listed)
   vec2 fragment = gl_FragCoord.xy;
#ifndef ISOFORM_GL41
   if (u_listed != 0)
   {
      uint place = uint(gl_FragCoord.y) * uint(u_resolution.x) + uint(gl_FragCoord.x);
      if (place >= refine_count)
      {
         out_color = vec4(0.0);
         out_pick = vec4(0.0);
         return;
      }
      uint pixel = refine_pixels[place];
      fragment = vec2(float(pixel & 0xFFFFu), float(pixel >> 16)) + 0.5;
   }
#endif

   // the ray runs from the near plane to the far plane through this pixel; works for perspective and orthographic
   vec3 ro;
   vec3 rd;
   float t_max;
   pixelRay(fragment + u_jitter, ro, rd, t_max);
   hit_coarseness = u_hit_coarseness;
   // Orthographic zoom stays fixed when the editor moves the eye back to
   // accommodate unknown bounds. Two NDC units span the visible height.
   if (u_inverse_view_projection[2].w == 0.0)
   {
      ray_precision_limit = 2.0 * length(u_inverse_view_projection[1].xyz);
   }
   const float any_distance = 1000.0;  // both grow alike with the distance
   pixel_tolerances =
      pixelFootprint(fragment + u_jitter, any_distance) / (RAYMARCH_HIT_FRACTION * min(any_distance, ray_precision_limit));
   const float least_pixel_tolerances = 2.5;
   ray_precision_scale = min(1.0, pixel_tolerances / least_pixel_tolerances);
   pixel_tolerances /= ray_precision_scale;

   // the ground hit is computed for every pixel, outside any branch, so the grid's screen derivatives stay valid
   float t_ground = (abs(rd.z) > 1e-9) ? (-ro.z / rd.z) : NO_HIT;
   vec2 ground = ro.xy + rd.xy * max(t_ground, 0.0);
   bool grid_visible = (u_show_grid != 0) && (t_ground > 0.0) && (t_ground < t_max);
   // listed fragments sit next to other pixels than their own, so screen derivatives mean nothing for them
   vec2 footprint = fwidth(ground);
   if (u_listed != 0)
   {
      vec2 position = fragment + u_jitter;
      footprint = abs(groundPoint(position + vec2(1.0, 0.0)) - ground) + abs(groundPoint(position + vec2(0.0, 1.0)) - ground);
   }
   GridCoverage grid = gridCoverage(ground, footprint, t_ground, abs(ro.z));

#ifdef COST_VIEW
   cost_sampled = (u_cost_sample_spacing > 0) && all(equal(ivec2(fragment) % u_cost_sample_spacing, ivec2(0)));
#endif
#ifdef FIRST_HIT_SHADING
   vec3 hit_normal = vec3(0.0, 0.0, 1.0);
   Surface hit_surface;
#endif
#ifdef GRID_ONLY
   float t = NO_HIT;
#else
#ifndef COST_VIEW
   vec3 reused;
   if (reusedBackground(fragment, reused))
   {
      // the pick target keeps the first sample; it is not written during smoothing samples
      out_color = vec4(reused, 1.0);
      out_pick = vec4(NO_HIT, NO_HIT, 0.0, 0.0);
      return;
   }
#endif
#ifdef FIRST_HIT_SHADING
   float t = firstHit(ro, rd, t_max, hit_normal, hit_surface);
#else
   float t = raymarch(ro, rd, 0.0, t_max);
#endif
#endif
#ifdef SCENE_HAS_WATER
   bool below = underWater(ro);
   float t_water = waterInFront(fragment + u_jitter, ro, rd, t, below);
#endif
   vec3 color;
   float object_id = NO_HIT;
   float see_through = 0.0;  // 1 when the first hit is glass (see RefinementMask)
   float facing = 0.0;
   vec3 grid_weight = vec3(1.0);
   if (t > 0.0)
   {
      vec3 p = ro + rd * t;
#ifdef FIRST_HIT_SHADING
      vec3 n = hit_normal;
      Surface surface = hit_surface;
#else
      vec3 n = sceneNormal(p, t);
      surface_normal = n;
      surface_ray = rd;
      Surface surface = mapSurface(p);
#endif
      object_id = surface.object_id;
      see_through = (surface.transmission > 0.0) ? 1.0 : 0.0;
      facing = packedDirection(u_view_rotation * n);
#ifdef SURFACE_CHECK
      color = surfaceCheckColor(p, n, rd, pixelFootprint(fragment + u_jitter, t), surface);
      if (t_ground >= t)
      {
         grid_weight = vec3(0.0);
      }
#else
      int id = int(round(object_id));
      vec3 behind = vec3(0.0);
      vec3 lit = vec3(0.0);
      if (u_matcap != 0)
      {
         // glass lets the background and the grid show through
#ifdef FIRST_HIT_SHADING
         color = matcapColor(rd, n, surface.color);
#else
         float see_through;
         color = matcapSeeThrough(ro, rd, t, t_max, n, surface, see_through);
         color += see_through * toDisplay(viewportBackdrop(rd));
         behind = vec3(see_through);
#endif
      }
      else
      {
#ifdef FIRST_HIT_SHADING
         lit = shadeDraft(rd, bumpedNormal(n, rd), surface);
#else
#ifdef SCENE_HAS_WATER
         if ((t_water < 0.0) || (u_draft != 0))
#endif
         {
            lit = shadeHit(ro, rd, t, t_max, n, surface, behind, u_draft != 0);
         }
#endif
#ifdef SCENE_HAS_WATER
         lit = throughWater(lit, ro, rd, t_water, t, t_max, below);
#endif
         color = toDisplay(lit + behind * viewportBackdrop(rd));
      }
      if (t_ground >= t)
      {
         grid_weight = behind;
      }
      if (!isFinite(n) || !isFinite(lit) || !isFinite(behind))
      {
#ifndef ISOFORM_GL41
         atomicAdd(shading_failures, 1u);
#endif
         color = SHADING_FAILURE_COLOR;
      }
      if ((id == u_hovered_id) && (id != u_selected_id))
      {
         color = mix(color, vec3(1.0), HOVER_BRIGHTEN);
      }
#ifndef FIRST_HIT_SHADING
      color = printCheckColor(color, p, n);
#endif
#endif
   }
   else
   {
      vec3 far = viewportBackdrop(rd);
#ifdef SCENE_HAS_WATER
      if (u_matcap == 0)
      {
         far = throughWater(far, ro, rd, t_water, 1.0e6, t_max, below);
      }
#endif
      color = toDisplay(far);
   }

   // the grid shows where the ground is nearer than the model, so the model hides it and it shows through below Z = 0
   if (grid_visible)
   {
      color = mix(color, drawGrid(color, grid), grid_weight);
   }

   out_color = vec4(color, 1.0);
   out_pick = vec4(object_id, t, see_through, facing);
#ifdef COST_VIEW
   uint calls = (u_cost_stage < 0) ? (cost_calls[0] + cost_calls[1] + cost_calls[2] + cost_calls[3]) : cost_calls[u_cost_stage];
   uint parts = (u_cost_stage < 0) ? (cost_parts[0] + cost_parts[1] + cost_parts[2] + cost_parts[3]) : cost_parts[u_cost_stage];
   // evaluations reach red at 4096, parts (a few dozen per evaluation) at 65536
   out_color = vec4((u_cost_parts != 0) ? costColor(parts, 16.0) : costColor(calls, 12.0), 1.0);
   out_pick.z = float(calls);
   out_pick.w = float(parts);
#endif
}
