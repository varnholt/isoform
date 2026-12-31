// Helpers for the wear masks (library/masks: Worn Edges, Worn Patches, Grime, Settled, Scratches, Streaks). Only part of
// a scene that uses one of them. Their names start with wear, which is how the scene code finds out (libraryCode()).

// the surface's direction in the space of the layer's pattern, set before the layers of a shape that reads it
vec3 wear_shape_normal = vec3(0.0, 0.0, 1.0);

vec3 wearShapeNormal()
{
   return wear_shape_normal;
}

// a point laid out for a pattern of this size (mm); every seed reads another part of the noise
vec3 wearPoint(vec3 p, float size, float seed)
{
   return p / size + seed * vec3(7.31, 3.17, 5.83);
}

// fbm spread out so that about a share x of all points lies below x
float wearNoise(vec3 p)
{
   return smoothstep(0.22, 0.78, fbm(p));
}

// what a soft, rubbed layer leaves uncovered in its fine grain; a crisp one (softness 0) covers everything
float wearGrain(vec3 p, float size, float softness, float seed)
{
   return mix(1.0, smoothstep(0.1, 0.9, wearNoise(wearPoint(p, 0.35 * size, seed))), softness);
}

vec3 wearHash(vec3 p)
{
   p = fract(p * vec3(0.1031, 0.1030, 0.0973));
   p += dot(p, p.yxz + 33.33);
   return fract((p.xxy + p.yxx) * p.zyx);
}

// How fast the distance grows off the surface: 1 for a true distance, less where a modifier such as Pattern Displacement
// keeps it on the safe side. Distances divided by it are true ones near the surface.
#ifdef SHADERTOY_EXPORT
float wearSlope(vec3 p, vec3 n, float size)
{
   float probe = 0.02 * size;
   float outside = 0.0;
   float inside = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 2; i++)
   {
      outside = inside;
      inside = map(p + n * ((i == 0) ? probe : -probe));
   }
   return clamp((outside - inside) / (2.0 * probe), 0.05, 1.0);
}

// about +1 on a sharp outer edge, -1 in an inner corner, 0 on flat parts, also where distances are not true ones
float wearCurvature(ShapeAround shape)
{
   return clamp(shape.curvature / shape.slope, -1.0, 1.0);
}
#else
float wearSlope(vec3 p, vec3 n, float size)
{
   float probe = 0.02 * size;
   return clamp((map(p + n * probe) - map(p - n * probe)) / (2.0 * probe), 0.05, 1.0);
}

float wearCurvature(vec3 p, vec3 n, float width, float slope)
{
   return clamp(surfaceCurvature(p, n, width) / slope, -1.0, 1.0);
}

float wearOcclusion(vec3 p, vec3 n, float reach, float slope)
{
   float occlusion = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 5; i++)
   {
      float h = reach * float(i + 1) / 5.0;
      occlusion += clamp((h - map(p + n * h) / slope) / h, 0.0, 1.0);
   }
   return occlusion / 5.0;
}
#endif

// 1 where nothing is above the point, 0 under a roof, with a soft border
float wearOpenSky(vec3 p, vec3 n, float start)
{
   vec3 origin = p + n * 0.1 * start;
   float slope = wearSlope(p, n, start);
   float open = 1.0;
   float t = start;
   for (int i = SURFACE_LOOP_ZERO; i < 10; i++)
   {
      float d = map(origin + vec3(0.0, 0.0, t));
      open = min(open, 12.0 * d / (slope * t));  // displaced shapes give uneven distances: only what is close counts
      if (open <= 0.0)
      {
         return 0.0;
      }
      t += max(d, 0.25 * t);
   }
   return smoothstep(0.0, 1.0, open);
}

// Straight scratches up to one unit long, at most one per unit cell. n is the surface's direction at p. Each scratch is
// where a thin upright slab through a random point cuts the surface, so it runs over any shape at its true width.
float wearScratches(vec3 p, vec3 n, float width, float share, float unevenness, float seed)
{
   float cover = 0.0;
   vec3 first = floor(p - 0.5);
   for (int i = SURFACE_LOOP_ZERO; i < 8; i++)
   {
      vec3 cell = first + vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
      vec3 pick = wearHash(cell + seed * 17.0 + 0.5);
      if (pick.x > share)
      {
         continue;
      }
      vec3 to = p - (cell + wearHash(cell + seed * 17.0 + 71.5));
      float reach = 0.5 * mix(1.0, 0.25 + 0.75 * pick.y, unevenness);
      float along = length(to) / reach;
      if (along >= 1.0)
      {
         continue;
      }
      vec3 across = wearHash(cell + seed * 17.0 + 133.5) - 0.5;
      across = normalize(across - n * dot(across, n) + vec3(1.0e-5));
      float half_width = 0.5 * width * (1.0 - along * along);
      float line = 1.0 - smoothstep(0.6 * half_width, half_width + 1.0e-5, abs(dot(to, across)));
      cover = max(cover, line * mix(1.0, 0.3 + 0.7 * pick.z, unevenness));
   }
   return cover;
}

// Where the water that runs over p came from: the point uphill of it at the given height. All points below it on the
// surface give the same one, so what is read there runs down any shape without a break. Where the surface ends below that
// height (a wall below its top edge), it is the point straight above p.
#ifdef SHADERTOY_EXPORT
// Finding it asks for the distance to the whole scene. So a look only notes here what it needs, the renderer finds it in
// its one loop (findWearSource() below), and then asks for the look again.
const int WEAR_SOURCES = 8;       // more than the looks at one point ask for
const int WEAR_SOURCE_STEPS = 7;  // distances for each: two for the slope, four on the way and one at its end
vec3 wear_sources[WEAR_SOURCES];
int wear_source_count = 0;

vec3 wearSource(vec3 p, vec3 n, float height)
{
   for (int i = SURFACE_LOOP_ZERO; i < wear_source_count; i++)
   {
      if (abs(wear_sources[i].z - height) < 1.0e-4)
      {
         return wear_sources[i];
      }
   }
   vec3 above = vec3(p.xy, height);
   if (wear_source_count < WEAR_SOURCES)
   {
      wear_sources[wear_source_count] = above;
      wear_source_count++;
   }
   return above;
}

float wearSourceProbe(vec3 p, float height)
{
   return 0.02 * (0.1 * abs(height - p.z) + 0.1);
}

// where step i asks for the distance
vec3 wearSourcePoint(vec3 p, vec3 n, int i)
{
   vec3 source = wear_sources[i / WEAR_SOURCE_STEPS];
   int at = i % WEAR_SOURCE_STEPS;
   float probe = wearSourceProbe(p, source.z);
   return (at < 2) ? (p + n * ((at == 0) ? probe : -probe)) : source;
}

// Step i, with the distance d there; false after the last one. steepness is kept between the steps.
bool findWearSource(vec3 p, vec3 n, int i, float d, inout float steepness)
{
   int index = i / WEAR_SOURCE_STEPS;
   int at = i % WEAR_SOURCE_STEPS;
   vec3 source = wear_sources[index];
   float outwards = max(length(n.xy), 1.0e-4);
   float rise = abs(source.z - p.z);
   if (at == 0)
   {
      steepness = d;
   }
   else if (at == 1)
   {
      steepness = max(length(n.xy), 0.3) * clamp((steepness - d) / (2.0 * wearSourceProbe(p, source.z)), 0.05, 1.0);
   }
   else if (at < WEAR_SOURCE_STEPS - 1)
   {
      source.xy -= n.xy / outwards * clamp(d / steepness, -2.0 * rise, 2.0 * rise);
   }
   else
   {
      source.xy = mix(source.xy, p.xy, smoothstep(0.02, 0.1, abs(d) / steepness / max(rise, 1.0e-4)));
   }
   wear_sources[index] = source;
   return i + 1 < wear_source_count * WEAR_SOURCE_STEPS;
}
#else
vec3 wearSource(vec3 p, vec3 n, float height)
{
   float steepness = max(length(n.xy), 0.3) * wearSlope(p, n, 0.1 * abs(height - p.z) + 0.1);
   vec2 outwards = n.xy / max(length(n.xy), 1.0e-4);
   vec3 source = vec3(p.xy, height);
   float reach = 2.0 * abs(height - p.z);
   for (int i = SURFACE_LOOP_ZERO; i < 4; i++)
   {
      source.xy -= outwards * clamp(map(source) / steepness, -reach, reach);
   }
   float missed = abs(map(source)) / steepness / max(abs(height - p.z), 1.0e-4);
   return vec3(mix(source.xy, p.xy, smoothstep(0.02, 0.1, missed)), height);
}
#endif
