// Shared renderer code: used by the editor viewport (GLSL 4.50) and by the Shadertoy export (GLSL ES 3.00),
// so both show the same picture. Needs map() and mapSurface() from the generated scene code.
// World units are millimetres, Z is up.
//
// Functions:
//   float raymarch(vec3 ro, vec3 rd, float t_min, float t_max)  distance along the ray to the surface, or -1.0
//   vec3 sceneNormal(vec3 p, float t)                           surface normal; t (ray distance) scales the epsilon
//   vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s)       lit colour in linear space
//   vec3 background(vec3 rd)                                    sky colour in linear space
//   vec3 toDisplay(vec3 linear)                                 tone map and gamma for the screen
// Constants: LIGHT_KEY_DIRECTION (the light that casts shadows), LIGHT_FILL_DIRECTION.

const int RAYMARCH_MAX_STEPS = 256;
const float RAYMARCH_STEP_SCALE = 0.9;  // below 1 so deformed fields (twist, bend) are not overshot
const float RAYMARCH_HIT_FRACTION = 0.0004;  // hit tolerance as a fraction of the ray distance
const float RAYMARCH_MIN_HIT = 0.002;  // millimetres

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
   vec2 k = vec2(1.0, -1.0);
   return normalize(
      k.xyy * map(p + k.xyy * e) + k.yyx * map(p + k.yyx * e) + k.yxy * map(p + k.yxy * e) + k.xxx * map(p + k.xxx * e)
   );
}

float ambientOcclusion(vec3 p, vec3 n)
{
   float occlusion = 0.0;
   float falloff = 1.0;
   for (int i = 1; i <= 5; i++)
   {
      float h = 0.8 * float(i);  // millimetres
      occlusion += (h - map(p + n * h)) * falloff;
      falloff *= 0.7;
   }
   return clamp(1.0 - 0.18 * occlusion, 0.0, 1.0);
}

float softShadow(vec3 ro, vec3 rd, float t_max)
{
   // iq's soft shadow: the closest miss along the ray decides the penumbra
   float result = 1.0;
   float t = 0.05;
   for (int i = 0; i < 64; i++)
   {
      float h = map(ro + rd * t);
      result = min(result, 10.0 * h / t);
      t += clamp(h, 0.05, 20.0);
      if (result < 0.002 || t > t_max)
      {
         break;
      }
   }
   return clamp(result, 0.0, 1.0);
}

vec3 background(vec3 rd)
{
   float up = clamp(rd.z * 0.5 + 0.5, 0.0, 1.0);
   return mix(vec3(0.16, 0.17, 0.19), vec3(0.34, 0.37, 0.42), up);
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 rd, Surface s)
{
   vec3 key_direction = LIGHT_KEY_DIRECTION;
   vec3 fill_direction = LIGHT_FILL_DIRECTION;
   vec3 v = -rd;
   float ao = ambientOcclusion(p, n);
   float shadow = softShadow(p + n * 0.01, key_direction, 1000.0);

   // simple metal/rough model: Lambert diffuse, Blinn-Phong highlight whose width follows roughness
   vec3 h = normalize(key_direction + v);
   float shininess = mix(256.0, 4.0, s.roughness);
   float specular = pow(max(dot(n, h), 0.0), shininess) * (shininess + 8.0) / 25.0;
   vec3 specular_color = mix(vec3(0.04), s.color, s.metallic);
   vec3 diffuse_color = s.color * (1.0 - s.metallic);
   float fresnel = pow(1.0 - max(dot(n, v), 0.0), 5.0);

   vec3 color = vec3(0.0);
   color += diffuse_color * max(dot(n, key_direction), 0.0) * shadow * vec3(1.0, 0.96, 0.9) * 1.6;
   color += specular_color * specular * shadow * 1.6;
   color += diffuse_color * max(dot(n, fill_direction), 0.0) * vec3(0.55, 0.62, 0.75) * 0.35;
   color += diffuse_color * (0.5 + 0.5 * n.z) * vec3(0.32, 0.36, 0.42) * ao;
   color += mix(specular_color, vec3(1.0), fresnel) * background(reflect(rd, n)) * ao * (1.0 - s.roughness) * 0.6;
   return color + s.emission;
}

vec3 toDisplay(vec3 linear)
{
   vec3 mapped = linear / (1.0 + linear);  // Reinhard keeps highlights from clipping
   return pow(mapped, vec3(1.0 / 2.2));
}
