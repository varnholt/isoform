// High quality pictures: follows light through the scene, bounce by bounce, one random path per pixel and pass. The
// passes are added up as linear light and averaged by the caller, so the grain fades the more passes are drawn.
// Follows the generated scene code, bakeddistance.glsl and shading.glsl. Needs a #version line in front.
//
// Glowing surfaces light the scene like lamps when a path meets them; the scene's own lights are asked directly at
// every bounce. Without either, the backdrop and its soft boxes light the scene.

layout(location = 0) out vec4 out_light;  // rgb: linear light, a: 1 for a counted path

uniform mat4 u_inverse_view_projection;
uniform vec2 u_resolution;
uniform int u_pass;
uniform int u_bounces;
uniform float u_exposure;
uniform vec4 u_haze;  // rgb: colour of the air, a: how much of it lies in one millimetre
uniform float u_vignette;  // how much darker the picture's corners get
uniform int u_resolve;  // 1: turns the light added up so far into the picture's colours instead of tracing
layout(binding = 0) uniform sampler2D u_light;
uniform float u_firefly_limit;  // a single path is never brighter than this, which removes stray bright dots

const float PI_PATH = 3.14159265;

// what a path meets outside the scene: the picture's backdrop when seen straight on or through glass, afterwards the
// studio with its soft boxes, which lights scenes without lamps of their own
vec3 surroundings(vec3 rd, bool seen_directly)
{
   return seen_directly ? background(rd) : (studioEnvironment(rd, 0.0) * ambientLight());
}

uint random_state;

// PCG hash, a new well-mixed number per call
float random()
{
   random_state = random_state * 747796405u + 2891336453u;
   uint word = ((random_state >> ((random_state >> 28u) + 4u)) ^ random_state) * 277803737u;
   return float((word >> 22u) ^ word) * (1.0 / 4294967296.0);
}

void seedRandom(uvec2 pixel, uint pass)
{
   random_state = pixel.x + pixel.y * 65536u;
   random();
   random_state += pass * 2654435769u;
   random();
}

mat3 basisAround(vec3 n)
{
   vec3 side = normalize((abs(n.z) < 0.9) ? cross(n, vec3(0.0, 0.0, 1.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
   return mat3(side, cross(n, side), n);
}

vec3 diffuseDirection(vec3 n)
{
   float radius = sqrt(random());
   float angle = 2.0 * PI_PATH * random();
   return basisAround(n) * vec3(radius * cos(angle), radius * sin(angle), sqrt(max(1.0 - radius * radius, 0.0)));
}

// the half vector of a GGX surface, drawn by how often the microscopic facets face that way
vec3 facetNormal(vec3 n, float roughness)
{
   float alpha = max(roughness * roughness, 0.0005);
   float u = random();
   float angle = 2.0 * PI_PATH * random();
   float cos_theta = sqrt((1.0 - u) / (1.0 + (alpha * alpha - 1.0) * u));
   float sin_theta = sqrt(max(1.0 - cos_theta * cos_theta, 0.0));
   return basisAround(n) * vec3(sin_theta * cos(angle), sin_theta * sin(angle), cos_theta);
}

// light of the scene's lamps on a matte surface, each asked with a shadow ray
vec3 lampLight(vec3 p, vec3 n, float start)
{
   vec3 light = vec3(0.0);
   for (int i = SHADING_ZERO; i < SCENE_LIGHT_COUNT; i++)
   {
      SceneLight lamp = sceneLight(i);
      vec3 to_light;
      float attenuation;
      sampleLight(lamp, p, to_light, attenuation);
      // a soft lamp is spread out: each path looks at another point of it
      to_light = normalize(to_light + lamp.softness * 0.1 * diffuseDirection(to_light));
      float facing = dot(n, to_light);
      if ((facing <= 0.0) || (attenuation <= 0.0))
      {
         continue;
      }
      float reach = (lamp.type == 0) ? 1.0e6 : length(lamp.position - p);
      if (!lamp.cast_shadows || (raymarch(p, to_light, start, reach) < 0.0))
      {
         light += lamp.color * lamp.intensity * attenuation * facing;
      }
   }
   return light;
}

#ifdef SCENE_HAS_LAMPS
// light of one random point on a glowing shape on a matte surface
vec3 glowLight(vec3 p, vec3 n, float start)
{
   vec3 point;
   vec3 lamp_normal;
   float area;
   sceneLamp(p, vec4(random(), random(), random(), random()), random(), point, lamp_normal, area);
   vec3 to_lamp = point - p;
   float distance = length(to_lamp);
   to_lamp /= distance;
   float facing = max(dot(n, to_lamp), 0.0) * max(-dot(lamp_normal, to_lamp), 0.0);
   if ((area <= 0.0) || (facing <= 0.0))
   {
      return vec3(0.0);
   }
   float t = raymarch(p, to_lamp, start, distance + 5.0);
   if ((t < 0.0) || (t < distance - 20.0))
   {
      return vec3(0.0);
   }
   surface_normal = lamp_normal;
   return mapSurface(p + to_lamp * t).emission * facing * area / (PI_PATH * distance * distance);
}
#endif

vec3 followPath(vec3 ro, vec3 rd, float t_max)
{
   vec3 light = vec3(0.0);
   vec3 share = vec3(1.0);  // how much of what is found next reaches the eye
   float t_min = 0.0;
   bool seen_directly = true;
   bool lamps_asked = false;  // the last bounce already asked the glowing shapes for their light
   for (int bounce = 0; bounce <= u_bounces; bounce++)
   {
      float t = raymarch(ro, rd, t_min, t_max);
      if (u_haze.a > 0.0)
      {
         float clear = (t < 0.0) ? 0.0 : exp(-t * u_haze.a);
         light += share * (1.0 - clear) * u_haze.rgb;
         share *= clear;
      }
      if (t < 0.0)
      {
         light += share * surroundings(rd, seen_directly);
         break;
      }
      vec3 p = ro + rd * t;
      vec3 n = sceneNormal(p, t);
      surface_normal = n;
      Surface surface = mapSurface(p);
      bool counted = false;
#ifdef SCENE_HAS_LAMPS
      counted = lamps_asked && any(greaterThan(surface.emission, vec3(0.0))) && isSceneLamp(surface.object_id);
#endif
      lamps_asked = false;
      if (!counted)
      {
         light += share * surface.emission;
      }
      n = (dot(n, rd) > 0.0) ? -n : n;
      float start = shadowStart(hitTolerance(t));

      // a mirror-like coat over the body colour; metals have only the coat, in their own colour
      vec3 facet = facetNormal(n, surface.roughness);
      vec3 mirrored = reflect(rd, facet);
      vec3 f0 = mix(vec3(0.04), surface.color, surface.metallic);
      vec3 coat = fresnelSchlick(max(dot(-rd, facet), 0.0), f0);
      float coat_chance = clamp(max(coat.r, max(coat.g, coat.b)), 0.05, 1.0);
      if (surface.metallic >= 0.999)
      {
         coat_chance = 1.0;
      }
      if (random() < coat_chance)
      {
         if (dot(mirrored, n) <= 0.0)
         {
            break;
         }
         share *= coat / coat_chance;
         rd = mirrored;
      }
      else
      {
         share *= (1.0 - coat) * (1.0 - surface.metallic) / (1.0 - coat_chance);
         share *= surface.color;
         if (random() < surface.transmission)
         {
            // thin glass: straight on through, tinted; start past this surface
            ro = p;
            t_min = start;
            continue;
         }
         light += share * lampLight(p, n, start);
#ifdef SCENE_HAS_LAMPS
         light += share * glowLight(p, n, start);
         lamps_asked = true;
#endif
         rd = diffuseDirection(n);
      }
      ro = p;
      t_min = start;
      t_max = 1.0e6;
      seen_directly = false;

      // dim paths end early, the survivors make up for them
      if (bounce > 1)
      {
         float survival = clamp(max(share.r, max(share.g, share.b)), 0.05, 1.0);
         if (random() > survival)
         {
            break;
         }
         share /= survival;
      }
   }
   return light;
}

void main()
{
   if (u_resolve != 0)
   {
      vec2 corner = gl_FragCoord.xy / u_resolution * 2.0 - 1.0;
      vec4 sum = texelFetch(u_light, ivec2(gl_FragCoord.xy), 0);
      out_light = vec4(toDisplay(sum.rgb / max(sum.a, 1.0) * u_exposure * (1.0 - u_vignette * dot(corner, corner))), 1.0);
      return;
   }
   seedRandom(uvec2(gl_FragCoord.xy), uint(u_pass));
   vec2 position = floor(gl_FragCoord.xy) + vec2(random(), random());
   vec2 ndc = position / u_resolution * 2.0 - 1.0;
   vec4 near_point = u_inverse_view_projection * vec4(ndc, -1.0, 1.0);
   vec4 far_point = u_inverse_view_projection * vec4(ndc, 1.0, 1.0);
   vec3 ro = near_point.xyz / near_point.w;
   vec3 ray = far_point.xyz / far_point.w - ro;
   vec3 light = followPath(ro, normalize(ray), length(ray));
   // a broken path (NaN or infinite) is left out instead of spoiling the pixel for good
   bool sound = !any(isnan(light)) && !any(isinf(light));
   out_light = sound ? vec4(min(light, vec3(u_firefly_limit)), 1.0) : vec4(0.0);
}
