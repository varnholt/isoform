// How a view ray meets the scene, for the live view: marching, normals, shadows and the lighting of what it hits. Comes
// after the generated scene code, whose map(), mapSurface() and mapTransmission() it calls, and lighting.glsl.
// World units are millimetres, Z is up. The Shadertoy export has shadertoyrays.glsl instead: it draws the same picture
// with fewer calls of map(), which a browser's graphics driver builds much faster.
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

// shared lighting for full and draft shading: the scene lights plus the studio environment
vec3 lightModel(vec3 p, vec3 n, vec3 rd, Surface s, bool draft, float hit_tolerance)
{
   vec3 v = -rd;
   float ndv = max(dot(n, v), 0.0);
   float roughness = shadingRoughness(s);
   vec3 f0 = mirrorColor(s);
   vec3 albedo = matteColor(s);
   float ao = draft ? 1.0 : ambientOcclusion(p, geometricNormal(n));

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
         vec3 foam_at = vec3(NO_FOAM);
         vec3 through = draft ? vec3(1.0) : lightThroughWater(i, light, p, to_light, foam_at);
#ifdef SCENE_HAS_WATER
         through *= (foam_at.x != NO_FOAM) ? waterFoamShade(waterFoam(foam_at)) : 1.0;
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
   return color + surroundingLight(p, n, rd, s, ao, draft);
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

#ifdef SCENE_HAS_WATER
// the water's surface at t_water: the scene or the sky in its mirror, what lies behind it, the sun's glitter and foam
vec3 shadeWater(vec3 ro, vec3 rd, float t_water, float t_max, bool below)
{
   vec3 p = ro + rd * t_water;
   vec3 n = waterNormal(p.xy) * (below ? -1.0 : 1.0);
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
         color = mix(color, lightModel(p, vec3(0.0, 0.0, 1.0), rd, white, true, 0.0), foam);
      }
   }
   return color;
}
#endif
