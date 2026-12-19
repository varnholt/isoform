// Shared renderer code: used by the editor viewport (GLSL 4.50) and by the Shadertoy export (GLSL ES 3.00),
// so both show the same picture. Needs map() and mapSurface() from the generated scene code.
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
// Constants: LIGHT_KEY_DIRECTION (the light that casts shadows), LIGHT_FILL_DIRECTION.

// zero the compiler cannot see through: loops that start here are not unrolled, which keeps big scenes
// from inlining map() many times over and compiling for minutes
#define SHADING_ZERO int(min(gl_FragCoord.x, 0.0))

const int RAYMARCH_MAX_STEPS = 256;
const float RAYMARCH_STEP_SCALE = 0.9;  // below 1 so deformed fields (twist, bend) are not overshot
const float RAYMARCH_HIT_FRACTION = 0.0004;  // hit tolerance as a fraction of the ray distance
const float RAYMARCH_MIN_HIT = 0.002;  // millimetres
const int SEE_THROUGH_LAYERS = 4;  // glass surfaces a view ray passes; the one after that is shaded as opaque
const int SEE_THROUGH_SHADOW_LAYERS = 2;  // glass surfaces a shadow ray passes

// key light from front right above, fill light from back left; unit length so they can be used as they are
const vec3 LIGHT_KEY_DIRECTION = vec3(0.55347, -0.352208, 0.754732);
const vec3 LIGHT_FILL_DIRECTION = vec3(-0.744208, 0.620174, 0.248069);

float raymarch(vec3 ro, vec3 rd, float t_min, float t_max)
{
   float t = t_min;
   for (int i = 0; i < RAYMARCH_MAX_STEPS; i++)
   {
      float d = map(ro + rd * t);
      if (abs(d) < max(RAYMARCH_MIN_HIT, RAYMARCH_HIT_FRACTION * t))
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
   float e = max(0.0005 * t, 0.001);
   // a loop the compiler cannot unroll, so map() is inlined once here instead of four times (iq's trick);
   // the directions are (1,-1,-1), (-1,-1,1), (-1,1,-1), (1,1,1)
   vec3 n = vec3(0.0);
   for (int i = SHADING_ZERO; i < 4; i++)
   {
      vec3 k = 2.0 * vec3(((i + 3) >> 1) & 1, (i >> 1) & 1, i & 1) - 1.0;
      n += k * map(p + k * e);
   }
   return normalize(n);
}

float ambientOcclusion(vec3 p, vec3 n)
{
   float occlusion = 0.0;
   float falloff = 1.0;
   for (int i = SHADING_ZERO + 1; i <= 5; i++)
   {
      float h = 0.8 * float(i);  // millimetres
      occlusion += (h - map(p + n * h)) * falloff;
      falloff *= 0.7;
   }
   return clamp(1.0 - 0.18 * occlusion, 0.0, 1.0);
}

float hitTolerance(float t)
{
   return max(RAYMARCH_MIN_HIT, RAYMARCH_HIT_FRACTION * t);
}

// from a hit at t, steps through the solid behind it (negative distance) and returns where the ray is out again
float passThrough(vec3 ro, vec3 rd, float t, float t_max)
{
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

float softShadow(vec3 ro, vec3 rd, float t_min, float t_max)
{
   // iq's soft shadow: the closest miss along the ray decides the penumbra. Glass lets part of the light through,
   // and the penumbra gathered while approaching it is dropped, so it casts a lighter shadow without dark rims.
   // The march up to the next glass surface is a loop of its own that only calls map(): with the material lookup
   // inside it, every step paid for the code of the whole surface function.
   float penumbra = 1.0;
   float light = 1.0;
   float t = t_min;
   int steps = 0;
   for (int layer = SHADING_ZERO; layer <= SEE_THROUGH_SHADOW_LAYERS; layer++)
   {
      bool hit = false;
      for (; steps < 64; steps++)
      {
         float h = map(ro + rd * t);
         if (h < hitTolerance(t))
         {
            hit = true;
            break;
         }
         penumbra = min(penumbra, 10.0 * h / t);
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
      float transmission = (layer < SEE_THROUGH_SHADOW_LAYERS) ? mapSurface(ro + rd * t).transmission : 0.0;
      if (transmission <= 0.0)
      {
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
   return clamp(penumbra, 0.0, 1.0) * light;
}

vec3 background(vec3 rd)
{
   float up = clamp(rd.z * 0.5 + 0.5, 0.0, 1.0);
   return mix(vec3(0.16, 0.17, 0.19), vec3(0.34, 0.37, 0.42), up);
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s, float hit_tolerance)
{
   vec3 key_direction = LIGHT_KEY_DIRECTION;
   vec3 fill_direction = LIGHT_FILL_DIRECTION;
   vec3 v = -rd;
   float ao = ambientOcclusion(p, n);
   // the march stops within its tolerance of the surface, on either side, and further where a modifier shrinks the
   // distance; a shadow ray starting closer than a few tolerances could start inside and shadow a lit face in spots
   float shadow = softShadow(p + n * 0.01, key_direction, max(0.05, 4.0 * hit_tolerance), 1000.0);

   // simple metal/rough model: Lambert diffuse, Blinn-Phong highlight whose width follows roughness
   vec3 h = normalize(key_direction + v);
   float shininess = mix(256.0, 4.0, s.roughness);
   float specular = pow(max(dot(n, h), 0.0), shininess) * (shininess + 8.0) / 25.0;
   vec3 specular_color = mix(vec3(0.04), s.color, s.metallic);
   vec3 diffuse_color = s.color * (1.0 - s.metallic) * (1.0 - s.transmission);
   // clamped at 1 too: facing the eye head-on, rounding gives dot(n, v) a hair above 1, and pow() of the
   // negative rest is not a number, which drew flat faces seen straight from above black
   float fresnel = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);

   vec3 color = vec3(0.0);
   color += diffuse_color * max(dot(n, key_direction), 0.0) * shadow * vec3(1.0, 0.96, 0.9) * 1.6;
   color += specular_color * specular * shadow * 1.6;
   color += diffuse_color * max(dot(n, fill_direction), 0.0) * vec3(0.55, 0.62, 0.75) * 0.35;
   color += diffuse_color * (0.5 + 0.5 * n.z) * vec3(0.32, 0.36, 0.42) * ao;
   color += mix(specular_color, vec3(1.0), fresnel) * background(reflect(rd, n)) * ao * (1.0 - s.roughness) * 0.6;
   return color + s.emission;
}

// Quick shading while modelling: key, fill and sky light from the normal, with no shadows, no ambient occlusion and
// at most one extra hit for glass.
vec3 shadeDraft(vec3 rd, vec3 n, Surface s)
{
   vec3 h = normalize(LIGHT_KEY_DIRECTION - rd);
   float shininess = mix(256.0, 4.0, s.roughness);
   float specular = pow(max(dot(n, h), 0.0), shininess) * (shininess + 8.0) / 25.0;
   vec3 specular_color = mix(vec3(0.04), s.color, s.metallic);
   vec3 diffuse_color = s.color * (1.0 - s.metallic);

   vec3 light = max(dot(n, LIGHT_KEY_DIRECTION), 0.0) * vec3(1.0, 0.96, 0.9) * 1.3;
   light += max(dot(n, LIGHT_FILL_DIRECTION), 0.0) * vec3(0.55, 0.62, 0.75) * 0.35;
   light += (0.5 + 0.5 * n.z) * vec3(0.32, 0.36, 0.42);
   vec3 color = diffuse_color * light + specular_color * specular * 1.3;
   color += specular_color * background(reflect(rd, n)) * (1.0 - s.roughness) * 0.6;
   return color + s.emission;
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
      float thickness = passThrough(ro + (rd - inside) * t, inside, t, t_max) - t;
      ro += (inside - rd) * thickness;
      float exit_t = t + thickness;
      t = raymarch(ro, rd, exit_t, t_max);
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
   vec3 mapped = linear / (1.0 + linear);  // Reinhard keeps highlights from clipping
   return pow(mapped, vec3(1.0 / 2.2));
}
