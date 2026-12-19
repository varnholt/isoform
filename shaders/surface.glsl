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

#ifdef ISOFORM_IMAGE_TEXTURES
layout(binding = 2) uniform sampler2D isoform_image_0;
layout(binding = 3) uniform sampler2D isoform_image_1;
layout(binding = 4) uniform sampler2D isoform_image_2;
layout(binding = 5) uniform sampler2D isoform_image_3;
layout(binding = 6) uniform sampler2D isoform_image_4;
layout(binding = 7) uniform sampler2D isoform_image_5;
layout(binding = 8) uniform sampler2D isoform_image_6;
layout(binding = 9) uniform sampler2D isoform_image_7;

vec4 sampleMaterialImage(int image_index, vec2 uv)
{
   switch (image_index)
   {
      case 0:
         return texture(isoform_image_0, uv);
      case 1:
         return texture(isoform_image_1, uv);
      case 2:
         return texture(isoform_image_2, uv);
      case 3:
         return texture(isoform_image_3, uv);
      case 4:
         return texture(isoform_image_4, uv);
      case 5:
         return texture(isoform_image_5, uv);
      case 6:
         return texture(isoform_image_6, uv);
      case 7:
         return texture(isoform_image_7, uv);
   }
   return vec4(1.0, 0.0, 1.0, 1.0);
}
#else
vec4 sampleMaterialImage(int image_index, vec2 uv)
{
   return vec4(1.0, 0.0, 1.0, 1.0);
}
#endif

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
