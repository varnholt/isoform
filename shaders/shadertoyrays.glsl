// How the Shadertoy export turns pixels into pictures. Comes after the generated scene code, shading.glsl and the camera
// constants. It draws what the live view draws.
//
// A graphics driver writes map(), the whole scene, out in full at every place that calls it, and the time it needs to
// build the shader grows much faster than their number. Hence there is one such place, in carryOut(): a loop that asks for
// the distance at one point after another, until the task at hand is done:
//   WALK      follow a ray: from the camera, off the water, on behind glass, or from a surface to a light
//   MEASURE   the points round a surface that a ray met, which give its normal, how open the place is and its look
//   FOAM      how near the ground is below a point on the water, which makes the foam
//   SHORE     where the shore is that waves break along
//   DEPTH     how deep the water is, which gives its colour
//   SOURCES   where the water ran from that left streaks on the surface
// renderRay() then decides on the next task.
const int WALK = 0;
const int MEASURE = 1;
const int FOAM = 2;
const int SHORE = 3;
const int DEPTH = 4;
const int SOURCES = 5;

const float GRID_SPACING = 10.0;  // millimetres, like the lines of a print bed
const vec3 FLOOR_NORMAL = vec3(0.0, 0.0, 1.0);

// a scene without lights gets the studio key and fill
const int LIGHT_COUNT = (SCENE_LIGHT_COUNT == 0) ? 2 : SCENE_LIGHT_COUNT;
const int SHADOW_MAX_STEPS = 64;
const int GLASS_MAX_STEPS = 96;  // through the inside of one see-through solid

// the points of a MEASURE: the corners of a tetrahedron, some heights over the surface, and the surface itself
const int CORNERS = 4;
const int HEIGHTS = 5;
const int FIRST_POINTS = CORNERS + HEIGHTS + 2;  // twice at the surface itself: which shape it is, then its record
#ifdef SHAPE_SIZE_COUNT
// then the points around it for each size the looks ask about
const int MEASURE_POINTS = FIRST_POINTS + SHAPE_SIZE_COUNT * SHAPE_AROUND_POINTS;
#else
const int MEASURE_POINTS = FIRST_POINTS;
#endif

#ifdef SCENE_HAS_WATER
const int VIEW_RAYS = 3;  // to the water, its mirror image, and what lies in it
#elif defined(SCENE_HAS_GLASS)
const int VIEW_RAYS = SEE_THROUGH_LAYERS + 2;
#else
const int VIEW_RAYS = 1;
#endif
#ifdef SCENE_HAS_GLASS
const int MAX_GLASS_STEPS = (SEE_THROUGH_SHADOW_LAYERS + 1) * (GLASS_MAX_STEPS + 2);
#else
const int MAX_GLASS_STEPS = 0;
#endif
const int MAX_POINTS = RAYMARCH_MAX_STEPS + MAX_GLASS_STEPS + MEASURE_POINTS;  // more than any task needs
const int MAX_TASKS = VIEW_RAYS * (5 + 2 * LIGHT_COUNT) + 2;                   // a ray, its surface, streaks on it, the floor, foam and the lights; shore and depth once
const int DEPTH_POINTS = 10;

// A look at what lies round the scene, sky or studio: how much of it reaches the eye. renderRay() takes them one after
// another in a single place, for the clouds are a lot of code.
struct Glimpse
{
   vec3 direction;
   vec3 share;
   float roughness;   // blurs it
   bool is_backdrop;  // straight from the eye: also shows the sun, and the plain backdrop of a studio
};
const Glimpse NOTHING_MORE = Glimpse(vec3(0.0, 0.0, 1.0), vec3(0.0), 0.0, false);

vec3 seenAround(Glimpse glimpse)
{
#ifdef SCENE_HAS_SKY
   vec3 seen = mix(skyLight(glimpse.direction), skyAmbient(glimpse.direction), glimpse.roughness);
   return glimpse.share * (seen + (glimpse.is_backdrop ? skyDisc(glimpse.direction) : vec3(0.0)));
#else
   return glimpse.share * (glimpse.is_backdrop ? background(glimpse.direction) : studioEnvironment(glimpse.direction, glimpse.roughness));
#endif
}

struct Ray
{
   vec3 origin;
   vec3 direction;
   vec3 inside;      // its direction inside the glass it starts in, or zero when it starts in the open
   float start;      // distance along it, counted from the origin
   float travelled;  // how far it is from the camera to the origin
   vec3 share;       // how much of what it finds reaches the eye
   bool opaque;      // takes the next surface as solid
   bool in_water;
};

// a ray on its way
struct Walk
{
   Ray ray;
   float t;
   float t_max;
   float sharpness;  // of the shadow, or 0 for a ray that looks for a surface
   int steps_left;
   bool found;       // it ended at a surface
   float penumbra;
   float light;      // a shadow ray: how much of the light comes past what is in the way
   bool inside;      // in glass
   int inside_steps;
   float exit;       // where it last left glass, or its start
   int panes;        // how many it went through
   bool asks_glass;  // stands on a surface and must know how see-through that is
};

// what a ray found
struct Hit
{
   vec3 p;
   vec3 n;         // the shape's own normal
   vec3 shaded_n;  // with the relief of the material
   vec3 direction;
   vec3 share;
   float t;          // distance from the camera
   float tolerance;  // how far from the surface the march may have stopped
   float occlusion;
   bool is_floor;
   float depth;      // how far under water, 0 above it
   Surface surface;
};

// what a ray met, before it is measured; t counts from the camera
Hit newHit(Ray ray, vec3 p, float t, bool is_floor)
{
   Surface unknown = Surface(0.0, vec3(0.0), 1.0, 0.0, vec3(0.0), 0.0, -1.0);
   return Hit(p, FLOOR_NORMAL, FLOOR_NORMAL, ray.direction, ray.share, t, hitTolerance(t), 1.0, is_floor, 0.0, unknown);
}

Walk startWalk(Ray ray, float t_max, float sharpness)
{
   int steps = (sharpness > 0.0) ? SHADOW_MAX_STEPS : RAYMARCH_MAX_STEPS;
   return Walk(ray, ray.start, t_max, sharpness, steps, false, 1.0, 1.0, ray.inside != vec3(0.0), 0, ray.start, 0, false);
}

vec3 walkPoint(Walk walk)
{
   return walk.ray.origin + (walk.inside ? walk.ray.inside : walk.ray.direction) * walk.t;
}

// One step, with the distance d at walkPoint(); false when the way is at its end. A shadow ray is iq's soft shadow: the
// closest miss along it decides the penumbra. Glass lets part of the light through, and the penumbra gathered while
// approaching it is dropped, so it casts a lighter shadow without dark rims.
bool walkOn(inout Walk walk, float d)
{
   bool is_shadow = walk.sharpness > 0.0;
   float tolerance = hitTolerance(walk.t);
#ifdef SCENE_HAS_GLASS
   if (walk.asks_glass)
   {
      walk.asks_glass = false;
      float transmission = trackedTransmission();
      walk.light *= 0.85 * transmission;
      walk.penumbra = 1.0;
      walk.ray.inside = walk.ray.direction;
      walk.inside = true;
      walk.inside_steps = 0;
      walk.panes++;
      return transmission > 0.0;
   }
   if (walk.inside)
   {
      if ((d > 2.0 * tolerance) || (walk.t > walk.t_max) || (walk.inside_steps >= GLASS_MAX_STEPS))
      {
         // out again, in the direction it had before the glass
         walk.ray.origin += (walk.ray.inside - walk.ray.direction) * walk.t;
         walk.inside = false;
         walk.exit = walk.t;
      }
      else
      {
         walk.t += max(abs(d) * RAYMARCH_STEP_SCALE, tolerance);
         walk.inside_steps++;
      }
      return true;
   }
#endif
   if ((is_shadow ? d : abs(d)) < tolerance)
   {
#ifdef SCENE_HAS_GLASS
      if (is_shadow && (walk.panes < SEE_THROUGH_SHADOW_LAYERS))
      {
         walk.asks_glass = true;
         return true;
      }
#endif
      walk.found = walk.t > 0.0;  // or the camera stands inside something
      walk.light = 0.0;
      return false;
   }
   if (is_shadow)
   {
      walk.penumbra = min(walk.penumbra, walk.sharpness * d / walk.t);
   }
   walk.t += is_shadow ? clamp(d, 0.05, 20.0) : (d * RAYMARCH_STEP_SCALE);
   walk.steps_left--;
   return (walk.t <= walk.t_max) && (walk.penumbra >= 0.002) && (walk.steps_left > 0);
}

// The points of a MEASURE and what their distances add up to: the slope of the distance is the normal, and how much
// nearer things are than the height over the surface tells how closed in the place is.
vec3 tetrahedronCorner(int i)
{
   return 2.0 * vec3(((i + 3) >> 1) & 1, (i >> 1) & 1, i & 1) - 1.0;
}

float heightOver(int i)
{
   return 0.8 * float(i - CORNERS + 1);  // millimetres
}

vec3 measurePoint(Hit hit, int i)
{
#ifdef SHAPE_SIZE_COUNT
   if (i >= FIRST_POINTS)
   {
      int around = i - FIRST_POINTS;
      return shapeAroundPoint(hit.p, hit.n, SHAPE_SIZES[around / SHAPE_AROUND_POINTS], around % SHAPE_AROUND_POINTS);
   }
#endif
   float corner_reach = max(0.0005 * hit.t, 0.001);
   vec3 offset = (i < CORNERS) ? (tetrahedronCorner(i) * corner_reach) : (hit.n * heightOver(i));
   return hit.p + ((i < CORNERS + HEIGHTS) ? offset : vec3(0.0));
}

void measure(inout Hit hit, inout vec3 slope, int i, float d)
{
   if (i < CORNERS)
   {
      slope += tetrahedronCorner(i) * d;
      hit.n = (i == CORNERS - 1) ? normalize(slope) : hit.n;
   }
   else if (i < CORNERS + HEIGHTS)
   {
      hit.occlusion -= 0.18 * (heightOver(i) - d) * pow(0.7, float(i - CORNERS));
   }
#ifdef SHAPE_SIZE_COUNT
   else if (i >= FIRST_POINTS)
   {
      int around = i - FIRST_POINTS;
      int size = around / SHAPE_AROUND_POINTS;
      addToShapeAround(shapes_around[size], SHAPE_SIZES[size], around % SHAPE_AROUND_POINTS, d);
   }
#endif
}

// The point after point i: the sizes that no look at this place asks about are left out, and the floor has none.
int nextMeasurePoint(Hit hit, int i)
{
   i++;
#ifdef SHAPE_SIZE_COUNT
   for (; (i >= FIRST_POINTS) && (i < MEASURE_POINTS); i += SHAPE_AROUND_POINTS)
   {
      int around = i - FIRST_POINTS;
      if ((around % SHAPE_AROUND_POINTS != 0) || (!hit.is_floor && looksAskSize(around / SHAPE_AROUND_POINTS)))
      {
         break;
      }
   }
#endif
   return i;
}

// the share of a light from this direction that the surface returns
vec3 returnedLight(Hit hit, vec3 to_light)
{
   float ndl = dot(hit.shaded_n, to_light);
   if (ndl <= 0.0)
   {
      return vec3(0.0);
   }
   Surface s = hit.surface;
   vec3 v = -hit.direction;
   float ndv = max(dot(hit.shaded_n, v), 0.0);
   return brdfLight(hit.shaded_n, v, to_light, mirrorColor(s), matteColor(s), shadingRoughness(s), ndv, ndl);
}

// light i at a hit: what the surface returns of it where nothing is in the way, the direction towards it, how far its
// shadow ray goes (0 for a light without shadows) how sharp the shadow is, and
// where the light came in through the foam on water (NO_FOAM if it did not)
vec3 lightAt(int i, Hit hit, out vec3 to_light, out float reach, out float sharpness, out vec3 foam_at)
{
   vec3 arriving;
   reach = 1000.0;
   foam_at = vec3(NO_FOAM);
   sharpness = 10.0;
   if (hit.is_floor)
   {
      // the floor only catches the key light
      to_light = lightKeyDirection();
      reach = RAY_LENGTH;
      return (i == 0) ? hit.surface.color * max(to_light.z, 0.0) * vec3(1.0, 0.96, 0.9) * 1.6 : vec3(0.0);
   }
   if (SCENE_LIGHT_COUNT == 0)
   {
      bool key = i == 0;
      to_light = key ? DEFAULT_KEY_DIRECTION : DEFAULT_FILL_DIRECTION;
      arriving = key ? vec3(1.0, 0.96, 0.9) * 2.6 : vec3(0.55, 0.62, 0.75) * 0.7;
      reach = key ? reach : 0.0;
   }
   else
   {
      SceneLight light = sceneLight(i);
      float attenuation;
      sampleLight(light, hit.p, to_light, attenuation);
      arriving = light.color * light.intensity * attenuation * lightThroughWater(i, light, hit.p, hit.depth, to_light, foam_at);
      // the ray stops at the light for a lamp; a parallel light reaches the whole scene
      float distance = length(light.position - hit.p);
      reach = !light.cast_shadows ? 0.0 : ((light.type == 0) ? reach : max(distance - 1.0, 0.0));
      sharpness = shadowSharpness(light, distance);
   }
   return returnedLight(hit, to_light) * arriving * reliefTerminator(to_light);
}

// the floor's colour at p, t from the camera: its lines fade out where a pixel covers a good part of a grid cell, so the
// distance does not flicker
vec3 floorColor(vec3 p, float t, float pixel_angle)
{
   float footprint = t * pixel_angle;
   vec2 to_line = abs(fract(p.xy / GRID_SPACING + 0.5) - 0.5) * GRID_SPACING;
   float line = 1.0 - smoothstep(0.0, footprint, min(to_line.x, to_line.y));
   line *= 1.0 - smoothstep(0.05, 0.3, footprint / GRID_SPACING);
   return mix(vec3(0.36), vec3(0.24), line);
}

#ifdef SCENE_HAS_WATER
// the water's surface where a ray from above meets it, t from the camera and with this much foam: returns the sun's
// glitter and the foam, and sends the ray on as its mirror image and a second one into the water
vec3 meetWater(float t, float foam, inout Ray ray, out Ray into_water, out Glimpse glimpse)
{
   glimpse = NOTHING_MORE;
   vec3 rd = ray.direction;
   vec3 p = ray.origin + rd * t;
   vec3 n = waterFacingNormal(waterNormal(p.xy), rd);
   float facing = dot(-rd, n);
   if (facing < 0.02)
   {
      n = normalize(n - rd * (0.02 - facing));
      facing = 0.02;
   }
   float mirror = waterMirror(facing, false);
   vec3 color = vec3(0.0);
#ifdef SCENE_HAS_SKY
   vec3 half_way = normalize(skyToSun() - rd);
   float glitter = ggxDistribution(max(dot(n, half_way), 0.0), 0.012) * waterMirror(max(dot(-rd, half_way), 0.01), false) / (4.0 * facing);
   color += min(skySunlight() * glitter * step(0.0, dot(n, skyToSun())), vec3(20.0));
#endif
   if (foam > 0.0)
   {
      Surface white = Surface(0.0, vec3(0.88), 0.9, 0.0, vec3(0.0), 0.0, -1.0);
#ifdef WATER_BREAKS
      vec3 up = waterFoamNormal(n);
#else
      vec3 up = vec3(0.0, 0.0, 1.0);
#endif
      Hit hit = Hit(p, up, up, rd, vec3(1.0), t, 0.0, 1.0, false, 0.0, white);
      vec3 lit = surroundingLight(p, up, rd, white, 1.0, 0.0, glimpse.direction, glimpse.share);
      glimpse.share *= foam;
      glimpse.roughness = shadingRoughness(white);
      for (int i = ZERO; i < SCENE_LIGHT_COUNT; i++)
      {
         SceneLight light = sceneLight(i);
         vec3 to_light;
         float attenuation;
         sampleLight(light, p, to_light, attenuation);
         lit += returnedLight(hit, to_light) * light.color * light.intensity * attenuation;
      }
      color = mix(color, lit, foam);
   }
   // steep waves: neither goes back through the surface
   vec3 mirrored = reflect(rd, n);
   vec3 bent = refract(rd, n, 1.0 / WATER_INDEX);
   mirrored = (mirrored.z > 0.0) ? mirrored : normalize(vec3(mirrored.xy, 0.004));
   bent = (bent.z < 0.0) ? bent : normalize(vec3(bent.xy, -0.004));
   ray = Ray(p, mirrored, vec3(0.0), 0.05, t, vec3((1.0 - foam) * mirror), true, false);
   into_water = Ray(p, bent, vec3(0.0), 0.05, t, vec3((1.0 - foam) * (1.0 - mirror)), true, true);
   return color;
}
#endif

#ifdef SCENE_HAS_GLASS
// the way on behind a see-through surface at t: tinted by the glass colour (a mild shift through the thickness)
Ray throughGlass(Ray ray, float t, vec3 n, Surface s, bool last)
{
   vec3 rd = ray.direction;
   float fresnel = 0.04 + 0.96 * pow(1.0 - clamp(dot(n, -rd), 0.0, 1.0), 5.0);
   // a parallel-sided pane: the ray gets its direction back at the exit
   vec3 inside = refract(rd, faceforward(n, rd, n), 1.0 / 1.12);
   return Ray(ray.origin + (rd - inside) * t, rd, inside, t, ray.travelled, ray.share * s.color * s.transmission * (1.0 - fresnel), last, false);
}
#endif

// Carries out one task, with the only call of map() in the renderer; returns the last distance. place is a point on the
// water for the tasks that are about it.
float carryOut(int task, inout Walk walk, inout Hit hit, vec3 place)
{
   float d = 0.0;
#ifdef WATER_BREAKS
   ShoreSearch shore;
   if (task == SHORE)
   {
      shore = startShoreSearch(place.xy);
   }
#endif
   float depth = 0.0;
   float steepness = 1.0;
   vec3 slope = vec3(0.0);
   int point = hit.is_floor ? CORNERS : 0;  // of a MEASURE; the floor's normal is known
   for (int i = ZERO; i < MAX_POINTS; i++)
   {
      vec3 p = (task == WALK) ? walkPoint(walk) : ((task == MEASURE) ? measurePoint(hit, point) : place);
#ifdef WATER_BREAKS
      p = (task == SHORE) ? shorePoint(shore, i) : p;
#endif
#ifdef WATER_DEEPENS
      p = (task == DEPTH) ? vec3(place.xy, waterLevel() - depth) : p;
#endif
#ifdef SCENE_HAS_STREAKS
      p = (task == SOURCES) ? wearSourcePoint(hit.p, hit.n, i) : p;
#endif
      recordSurface((task == MEASURE) ? (point == FIRST_POINTS - 1) : walk.asks_glass);
      d = map(p);
      recordSurface(false);

      bool goes_on = false;
      if (task == WALK)
      {
         goes_on = walkOn(walk, d);
      }
      else if (task == MEASURE)
      {
         measure(hit, slope, point, d);
         point = nextMeasurePoint(hit, point);
         goes_on = point < MEASURE_POINTS;
      }
#ifdef WATER_BREAKS
      else if (task == SHORE)
      {
         goes_on = findShoreFrom(shore, i, d);
      }
#endif
#ifdef WATER_DEEPENS
      else if (task == DEPTH)
      {
         goes_on = deepen(depth, d) && (i < DEPTH_POINTS - 1);
      }
#endif
#ifdef SCENE_HAS_STREAKS
      else if (task == SOURCES)
      {
         goes_on = findWearSource(hit.p, hit.n, i, d, steepness);
      }
#endif
      if (!goes_on)
      {
         break;
      }
   }
   return d;
}

// what the eye sees along a ray from the camera
vec3 renderRay(vec3 ro, vec3 rd, float pixel_angle)
{
   float t_far = RAY_LENGTH;
   float t_floor = 0.0;
   bool sees_floor = false;
#ifndef SCENE_HAS_WATER
   // water covers the floor, and what lies under its level must be found
   sees_floor = GROUND_SHADOW && (ro.z > 0.0) && (rd.z < 0.0);
   t_floor = sees_floor ? (-ro.z / rd.z) : 0.0;
   t_far = sees_floor ? min(t_floor, RAY_LENGTH) : RAY_LENGTH;
#endif

   vec3 floor_point = ro + rd * t_floor;

   vec3 color = vec3(0.0);
   Ray ray = Ray(ro, rd, vec3(0.0), 0.0, 0.0, vec3(1.0), false, false);
   Ray next = ray;  // where the picture goes on after this one, if has_next
   bool has_next = false;
   bool is_first = true;
   int panes = 0;

   int task = WALK;
   Walk walk = startWalk(ray, t_far, 0.0);
   Hit hit = newHit(ray, ro, 0.0, false);
   vec3 foam_at = vec3(0.0);
   int light = LIGHT_COUNT;  // the one being worked out, or LIGHT_COUNT before and after them
   vec3 light_color = vec3(0.0);

   Glimpse glimpse = NOTHING_MORE;
   bool is_done = false;

   for (int i = ZERO; i <= MAX_TASKS; i++)
   {
      if (glimpse.share != vec3(0.0))
      {
         color += seenAround(glimpse);
         glimpse.share = vec3(0.0);
      }
      if (is_done)
      {
         break;
      }
      float d = carryOut(task, walk, hit, foam_at);
#ifdef SCENE_HAS_WATER
      float foam = (task == FOAM) ? waterFoam(foam_at, d) : 0.0;
#endif
      bool on_light = light < LIGHT_COUNT;
      if (on_light)
      {
         // a shadow ray has arrived, or the foam its light came through is known
         light_color *= (task == WALK) ? (walk.light * clamp(walk.penumbra, 0.0, 1.0)) : 1.0;
#ifdef SCENE_HAS_WATER
         light_color *= (task == FOAM) ? waterFoamShade(foam) : 1.0;
         if ((task == WALK) && (foam_at.x != NO_FOAM) && (light_color != vec3(0.0)))
         {
            task = FOAM;
            continue;
         }
#endif
         color += light_color;
         light++;
      }
#ifdef WATER_DEEPENS
      else if (task == DEPTH)
      {
         task = FOAM;
         continue;
      }
#endif
      else if ((task == WALK) || (task == SHORE))
      {
         ray = walk.ray;
#ifdef WATER_BREAKS
         if (is_first && (task == WALK))
         {
            foam_at = vec3(shoreSearchStart(ro, rd, walk.found ? walk.t : 1.0e6), waterLevel());
            task = SHORE;
            continue;
         }
#endif
#ifdef SCENE_HAS_WATER
         if (is_first)
         {
            // the camera is taken to be above the water
            is_first = false;
            hit.t = waterHit(ro, rd, 0.0, walk.found ? walk.t : 1.0e6, false);
            if (hit.t > 0.0)
            {
               water_detail = hit.t * pixel_angle / sqrt(max(abs(rd.z), 0.01));
               foam_at = ro + rd * hit.t;
#ifdef WATER_DEEPENS
               task = DEPTH;
#else
               task = FOAM;
#endif
               continue;
            }
         }
         if (ray.in_water)
         {
            float dist = walk.found ? walk.t : 1.0e6;
            color += ray.share * waterGlow(ray.origin, ray.direction, dist);
            ray.share *= exp(-waterLoss() * dist);
         }
#endif
         // a pane and a solid behind it can share one stretch of inside: look at the far end before showing what lies past it
         bool shows_surface = walk.found || (ray.inside != vec3(0.0));
         walk.t = walk.found ? walk.t : walk.exit;
         if (shows_surface || sees_floor)
         {
            vec3 met = shows_surface ? (ray.origin + ray.direction * walk.t) : floor_point;
            hit = newHit(ray, met, shows_surface ? (ray.travelled + walk.t) : t_floor, !shows_surface);
            task = MEASURE;
            continue;
         }
#ifdef SCENE_HAS_WATER
         bool from_eye = ray.travelled == 0.0;
         glimpse = Glimpse(ray.direction, ray.in_water ? vec3(0.0) : ray.share, 0.0, from_eye);
#ifndef SCENE_HAS_SKY
         glimpse.share *= from_eye ? vec3(1.0) : ambientLight();
#endif
#else
         glimpse = Glimpse(rd, ray.share, 0.0, true);
#endif
      }
#ifdef SCENE_HAS_WATER
      else if (task == FOAM)
      {
         color += meetWater(hit.t, foam, ray, next, glimpse);
         has_next = true;
         walk = startWalk(ray, t_far, 0.0);
         task = WALK;
         continue;
      }
#endif
      else
      {
         hit.occlusion = clamp(hit.occlusion, 0.0, 1.0);
         hit.shaded_n = hit.n;
         bool shows_surface = !hit.is_floor;
         if (shows_surface)
         {
            surface_world = hit.p;
            surface_normal = hit.n;
            surface_ray = ray.direction;
#ifdef SCENE_HAS_STREAKS
            wear_source_count = (task == MEASURE) ? 0 : wear_source_count;
#endif
            hit.surface = trackedSurface(0.0);
#ifdef SCENE_HAS_STREAKS
            if ((task == MEASURE) && (wear_source_count > 0))
            {
               task = SOURCES;
               continue;
            }
#endif
#ifdef SCENE_HAS_GLASS
            shows_surface = walk.found || (hit.surface.transmission <= 0.0);
#endif
         }
         if (shows_surface)
         {
            // the light a frosted surface lets through is only followed in path traced pictures; here it looks solid
            hit.surface.transmission *= ray.opaque ? 0.0 : (1.0 - frosted(hit.surface.roughness, hit.surface.metallic));
#ifdef SCENE_HAS_GLASS
            if (hit.surface.transmission > 0.0)
            {
               panes++;
               next = throughGlass(ray, walk.t, hit.n, hit.surface, panes == SEE_THROUGH_LAYERS);
               has_next = true;
            }
#endif
#ifdef SCENE_HAS_WATER
            hit.depth = (hit.p.z < waterLevel() + waterTop()) ? max(waterHeight(hit.p.xy) - hit.p.z, 0.0) : 0.0;
            wetten(hit.surface, hit.p, hit.depth > 0.0);
#endif
            hit.shaded_n = bumpedNormal(hit.n, ray.direction);
            glimpse = NOTHING_MORE;
            color += hit.share * surroundingLight(
               hit.p, hit.shaded_n, ray.direction, hit.surface, hit.occlusion, hit.depth, glimpse.direction, glimpse.share
            );
            glimpse.share *= hit.share;
            glimpse.roughness = shadingRoughness(hit.surface);
            light = 0;
         }
         else if (hit.is_floor)
         {
            float haze = 1.0 - exp(-2.0 * t_floor / RAY_LENGTH);
            hit.surface = Surface(0.0, floorColor(hit.p, t_floor, pixel_angle), 1.0, 0.0, vec3(0.0), 0.0, -1.0);
            glimpse = Glimpse(rd, ray.share * haze, 0.0, true);
            hit.share *= hit.occlusion * (1.0 - haze);
            color += hit.share * hit.surface.color * vec3(0.32, 0.36, 0.42);
            light = 0;
         }
         else if (sees_floor)
         {
            // only the far side of a pane, with the floor behind it
            hit = newHit(ray, floor_point, t_floor, true);
            continue;
         }
         else
         {
            glimpse = Glimpse(rd, ray.share, 0.0, true);
         }
      }

      // the next light that reaches the surface, or else the next ray
      task = WALK;
      for (; light < LIGHT_COUNT; light++)
      {
         vec3 to_light;
         float reach;
         float sharpness;
         light_color = hit.share * lightAt(light, hit, to_light, reach, sharpness, foam_at);
         if (light_color == vec3(0.0))
         {
            continue;
         }
         if (reach > 0.0)
         {
            float start = hit.is_floor ? 0.05 : shadowStart(hit.tolerance);
            walk = startWalk(Ray(hit.p + hit.n * 0.01, to_light, vec3(0.0), start, 0.0, vec3(1.0), true, false), reach, sharpness);
            break;
         }
         if (foam_at.x != NO_FOAM)
         {
            task = FOAM;
            break;
         }
         color += light_color;
      }
      if (light == LIGHT_COUNT)
      {
         if (!has_next)
         {
            is_done = true;
            continue;
         }
         ray = next;
         has_next = false;
         walk = startWalk(ray, t_far, 0.0);
      }
   }
   return color;
}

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

void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
   vec3 ro = cameraPosition();
   vec3 forward = normalize(CAMERA_TARGET - ro);
   vec3 right = normalize(cross(forward, vec3(0.0, 0.0, 1.0)));
   vec3 up = cross(right, forward);
   float pixel_angle = 2.0 / (iResolution.y * LENS_ZOOM);

   vec3 color = vec3(0.0);
   for (int i = ZERO; i < ANTIALIASING; i++)
   {
      for (int j = ZERO; j < ANTIALIASING; j++)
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
