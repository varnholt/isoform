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

const float SHADING_PI = 3.14159265359;

// A small studio environment made from broad panels and a neutral room. It is sampled both for
// visible reflections and for indirect light, so glossy plastic reflects the same lights that
// illuminate it instead of receiving unrelated Blinn-Phong highlights.
float studioPanel(vec3 direction, vec3 normal, vec2 half_size)
{
   float facing = dot(direction, normal);
   if (facing <= 0.0)
   {
      return 0.0;
   }
   vec3 reference_up = (abs(normal.z) > 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
   vec3 right = normalize(cross(reference_up, normal));
   vec3 up = cross(normal, right);
   vec2 panel_point = vec2(dot(direction, right), dot(direction, up)) / facing;
   vec2 edge = 1.0 - smoothstep(half_size * 0.86, half_size, abs(panel_point));
   return edge.x * edge.y;
}

vec3 environmentRadiance(vec3 direction)
{
   float horizon = smoothstep(-0.55, 0.75, direction.z);
   vec3 room = mix(vec3(0.02, 0.022, 0.025), vec3(0.07, 0.08, 0.09), horizon);
   room += vec3(0.012, 0.014, 0.017) * (1.0 - abs(direction.z));

   float key_panel = studioPanel(direction, LIGHT_KEY_DIRECTION, vec2(0.34, 0.24));
   float fill_panel = studioPanel(direction, LIGHT_FILL_DIRECTION, vec2(0.42, 0.3));
   float top_panel = studioPanel(direction, normalize(vec3(-0.15, 0.15, 1.0)), vec2(0.52, 0.3));
   room += key_panel * vec3(2.8, 2.7, 2.5);
   room += fill_panel * vec3(0.8, 0.9, 1.1);
   room += top_panel * vec3(1.4, 1.5, 1.6);
   return room;
}

vec3 background(vec3 rd)
{
   float horizon = smoothstep(-0.55, 0.75, rd.z);
   return mix(vec3(0.11, 0.12, 0.14), vec3(0.2, 0.21, 0.23), horizon);
}

vec3 environmentIrradiance(vec3 n)
{
   vec3 reference_up = (abs(n.z) > 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
   vec3 tangent = normalize(cross(reference_up, n));
   vec3 bitangent = cross(n, tangent);
   vec3 average = environmentRadiance(n) * 0.4;
   average += environmentRadiance(normalize(n + tangent)) * 0.15;
   average += environmentRadiance(normalize(n - tangent)) * 0.15;
   average += environmentRadiance(normalize(n + bitangent)) * 0.15;
   average += environmentRadiance(normalize(n - bitangent)) * 0.15;
   return average * SHADING_PI;
}

vec3 environmentSpecular(vec3 direction, float roughness)
{
   vec3 reference_up = (abs(direction.z) > 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
   vec3 tangent = normalize(cross(reference_up, direction));
   vec3 bitangent = cross(direction, tangent);
   float spread = roughness * roughness * 0.55;
   vec3 average = environmentRadiance(direction) * 0.4;
   average += environmentRadiance(normalize(direction + tangent * spread)) * 0.15;
   average += environmentRadiance(normalize(direction - tangent * spread)) * 0.15;
   average += environmentRadiance(normalize(direction + bitangent * spread)) * 0.15;
   average += environmentRadiance(normalize(direction - bitangent * spread)) * 0.15;
   return average;
}

float distributionGGX(float n_dot_h, float alpha)
{
   float alpha_squared = alpha * alpha;
   float denominator = n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
   return alpha_squared / max(SHADING_PI * denominator * denominator, 1e-6);
}

float geometrySchlickGGX(float n_dot_v, float alpha)
{
   float k = (alpha + 1.0) * (alpha + 1.0) * 0.125;
   return n_dot_v / max(n_dot_v * (1.0 - k) + k, 1e-5);
}

vec3 fresnelSchlick(float v_dot_h, vec3 f0)
{
   return f0 + (1.0 - f0) * pow(1.0 - clamp(v_dot_h, 0.0, 1.0), 5.0);
}

vec3 directLight(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 diffuse_color, vec3 f0, float roughness)
{
   float n_dot_l = max(dot(n, l), 0.0);
   float n_dot_v = max(dot(n, v), 1e-4);
   if (n_dot_l <= 0.0)
   {
      return vec3(0.0);
   }
   vec3 h = normalize(v + l);
   float n_dot_h = max(dot(n, h), 0.0);
   float v_dot_h = max(dot(v, h), 0.0);
   float alpha = roughness * roughness;
   float distribution = distributionGGX(n_dot_h, alpha);
   float geometry = geometrySchlickGGX(n_dot_v, alpha) * geometrySchlickGGX(n_dot_l, alpha);
   vec3 fresnel = fresnelSchlick(v_dot_h, f0);
   vec3 specular = distribution * geometry * fresnel / max(4.0 * n_dot_v * n_dot_l, 1e-4);
   return (diffuse_color / SHADING_PI + specular) * radiance * n_dot_l;
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s, float hit_tolerance)
{
   vec3 v = -rd;
   float n_dot_v = max(dot(n, v), 1e-4);
   float roughness = clamp(s.roughness, 0.045, 1.0);
   float metallic = clamp(s.metallic, 0.0, 1.0);
   float ao = ambientOcclusion(p, n);
   vec3 f0 = mix(vec3(0.04), s.color, metallic);
   vec3 diffuse_color = s.color * (1.0 - metallic) * (1.0 - s.transmission);

   // The march may stop slightly inside the surface; start beyond its error tolerance to avoid
   // making the key-light shadow ray self-shadow the pixel that launched it.
   float shadow = softShadow(p + n * 0.01, LIGHT_KEY_DIRECTION, max(0.05, 4.0 * hit_tolerance), 1000.0);
   vec3 key_radiance = environmentRadiance(LIGHT_KEY_DIRECTION) * vec3(1.0, 0.98, 0.94);
   vec3 fill_radiance = environmentRadiance(LIGHT_FILL_DIRECTION);

   vec3 color = directLight(n, v, LIGHT_KEY_DIRECTION, key_radiance, diffuse_color, f0, roughness) * shadow;
   color += directLight(n, v, LIGHT_FILL_DIRECTION, fill_radiance, diffuse_color, f0, roughness);

   vec3 fresnel = fresnelSchlick(n_dot_v, f0);
   vec3 indirect_diffuse = diffuse_color * environmentIrradiance(n) / SHADING_PI;
   vec3 indirect_specular = environmentSpecular(reflect(rd, n), roughness) * fresnel;
   color += (indirect_diffuse + indirect_specular) * ao;
   return color + s.emission;
}

// Draft mode keeps the same material response and environment reflections, omitting costly
// visibility and ambient-occlusion marches while the user is editing.
vec3 shadeDraft(vec3 rd, vec3 n, Surface s)
{
   vec3 v = -rd;
   float roughness = clamp(s.roughness, 0.045, 1.0);
   float metallic = clamp(s.metallic, 0.0, 1.0);
   vec3 f0 = mix(vec3(0.04), s.color, metallic);
   vec3 diffuse_color = s.color * (1.0 - metallic) * (1.0 - s.transmission);
   vec3 color = directLight(n, v, LIGHT_KEY_DIRECTION, environmentRadiance(LIGHT_KEY_DIRECTION), diffuse_color, f0, roughness);
   color += directLight(n, v, LIGHT_FILL_DIRECTION, environmentRadiance(LIGHT_FILL_DIRECTION), diffuse_color, f0, roughness);
   color += diffuse_color * environmentIrradiance(n) / SHADING_PI;
   color += environmentSpecular(reflect(rd, n), roughness) * fresnelSchlick(max(dot(n, v), 0.0), f0);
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
