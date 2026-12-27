// Surface bake: for points near the surface (texels of a UV-unwrapped mesh), finds the nearest surface point and
// writes its normal, ambient occlusion and material look (colour, roughness, metallic; sculpt paint is part of
// mapSurface()). Comes after the generated scene code. World units are millimetres. With BAKE_SURFACE_COORDINATES
// defined it runs after surface check code instead and writes where each point lies in its shape's surface
// coordinates (SurfaceSampler::sampleCoordinates).

// two per point: the mesh position (xyz), then the interpolated mesh normal (xyz)
layout(std430, binding = 1) readonly buffer BakePoints
{
   vec4 point_data[];
};

#ifdef ISOFORM_GL41
// OpenGL 4.1 has no compute shaders: one point per bake point, its outputs captured in order
// (glportable::capturePoints)
out vec4 bake_normal;
out vec4 bake_color;
out vec4 bake_metallic;
#else
layout(local_size_x = 64) in;

// three per point: normal (xyz) and ambient occlusion (w, 1 is open), colour (rgb) and roughness (a), metallic (x) and
// curvature (y)
layout(std430, binding = 2) writeonly buffer BakeSamples
{
   vec4 sample_data[];
};
#endif

uniform int u_count;
uniform int u_steps;          // projection steps onto the surface; a uniform so the loop is kept
uniform float u_normal_step;  // millimetres
uniform float u_ao_distance;  // millimetres the occlusion looks out from the surface
uniform float u_curvature_step;  // millimetres between the samples the curvature compares

vec3 bakeGradient(vec3 p)
{
   const vec2 k = vec2(1.0, -1.0);
   float h = u_normal_step;
   return k.xyy * map(p + k.xyy * h) + k.yyx * map(p + k.yyx * h) + k.yxy * map(p + k.yxy * h) + k.xxx * map(p + k.xxx * h);
}

vec3 bakeNormal(vec3 p, vec3 fallback)
{
   vec3 g = bakeGradient(p);
   float l = length(g);
   return (l > 0.0) ? g / l : fallback;
}

// occlusion along a fixed set of directions in the hemisphere around n
float bakeOcclusion(vec3 p, vec3 n)
{
   vec3 a = (abs(n.z) < 0.9) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
   vec3 t = normalize(cross(a, n));
   vec3 b = cross(n, t);
   float occlusion = 0.0;
   float weight = 0.0;
   for (int i = 0; i < 12; i++)
   {
      // golden-angle spiral, cosine weighted
      float u = (float(i) + 0.5) / 12.0;
      float phi = float(i) * 2.39996323;
      float r = sqrt(u);
      vec3 dir = normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(1.0 - u));
      for (int s = 1; s <= 5; s++)
      {
         float h = u_ao_distance * float(s) / 5.0;
         float d = map(p + dir * h);
         float falloff = 1.0 / float(s);
         // an open flat surface is h * cos(angle) away; smoothed and deformed fields report less than the true
         // distance, so only geometry closer than half of that counts as occluding
         float open_distance = 0.5 * h * dot(dir, n);
         occlusion += clamp((open_distance - d) / open_distance, 0.0, 1.0) * falloff;
         weight += falloff;
      }
   }
   return clamp(1.0 - 2.0 * occlusion / weight, 0.0, 1.0);
}

// the field's Laplacian, twice the mean curvature (1/mm): positive on convex surfaces, negative in creases
float bakeCurvature(vec3 p)
{
   float h = u_curvature_step;
   float sum = map(p + vec3(h, 0.0, 0.0)) + map(p - vec3(h, 0.0, 0.0)) + map(p + vec3(0.0, h, 0.0)) + map(p - vec3(0.0, h, 0.0)) +
               map(p + vec3(0.0, 0.0, h)) + map(p - vec3(0.0, 0.0, h));
   return (sum - 6.0 * map(p)) / (h * h);
}

void main()
{
#ifdef ISOFORM_GL41
   int index = gl_VertexID;
#else
   int index = int(gl_GlobalInvocationID.x);
   if (index >= u_count)
   {
      return;
   }
#endif
   vec3 p = point_data[2 * index].xyz;
   vec3 mesh_normal = point_data[2 * index + 1].xyz;
   vec3 n = mesh_normal;
   for (int step = 0; step < u_steps; step++)
   {
      n = bakeNormal(p, n);
      p -= n * map(p);
   }
   n = bakeNormal(p, mesh_normal);
   surface_normal = n;
   surface_world = p;
   Surface s = mapSurface(p);
#ifdef BAKE_SURFACE_COORDINATES
   // surface check code: the colour holds (around, along, part + 1), the emission (ring, part length)
   vec4 look = vec4(s.color, s.object_id);
   vec4 extra = vec4(s.emission.xy, 0.0, 0.0);
#else
   vec4 look = vec4(s.color, s.roughness);
   vec4 extra = vec4(s.metallic, bakeCurvature(p), 0.0, 0.0);
#endif
#ifdef ISOFORM_GL41
   bake_normal = vec4(n, bakeOcclusion(p, n));
   bake_color = look;
   bake_metallic = extra;
#else
   sample_data[3 * index] = vec4(n, bakeOcclusion(p, n));
   sample_data[3 * index + 1] = look;
   sample_data[3 * index + 2] = extra;
#endif
}
