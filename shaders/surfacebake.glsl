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

// Compilers copy the whole scene into the program at every call of map() and stop at a size limit, so the samples are
// taken in loops with one call each. The loop ends are uniforms: a compiler unrolls short loops it can count.
uniform int u_gradient_samples;  // 5: the corners of a tetrahedron, then the point itself
uniform int u_around_samples;    // 60 for the occlusion, 67 with the curvature

const int OCCLUSION_DIRECTIONS = 12;
const int OCCLUSION_STEPS = 5;

// the field's normal at p (the fallback where it has none) and the distance at p
vec4 bakeNormalAndDistance(vec3 p, vec3 fallback)
{
   const vec3 corners[5] = vec3[5](vec3(1.0, -1.0, -1.0), vec3(-1.0, -1.0, 1.0), vec3(-1.0, 1.0, -1.0), vec3(1.0), vec3(0.0));
   vec3 g = vec3(0.0);
   float d = 0.0;
   for (int i = 0; i < u_gradient_samples; i++)
   {
      d = map(p + corners[i] * u_normal_step);
      g += corners[i] * d;
   }
   float l = length(g);
   return vec4((l > 0.0) ? g / l : fallback, d);
}

// x: occlusion along a fixed set of directions in the hemisphere around n. y: the field's Laplacian, twice the mean
// curvature (1/mm): positive on convex surfaces, negative in creases
vec2 bakeOcclusionAndCurvature(vec3 p, vec3 n)
{
   vec3 a = (abs(n.z) < 0.9) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
   vec3 t = normalize(cross(a, n));
   vec3 b = cross(n, t);
   const int occlusion_samples = OCCLUSION_DIRECTIONS * OCCLUSION_STEPS;
   float occlusion = 0.0;
   float weight = 0.0;
   float curvature = 0.0;
   for (int i = 0; i < u_around_samples; i++)
   {
      vec3 offset = vec3(0.0);
      float h = u_ao_distance * float(i % OCCLUSION_STEPS + 1) / float(OCCLUSION_STEPS);
      float open_distance = 0.0;
      int side = i - occlusion_samples;
      if (side < 0)
      {
         // golden-angle spiral, cosine weighted
         int index = i / OCCLUSION_STEPS;
         float u = (float(index) + 0.5) / float(OCCLUSION_DIRECTIONS);
         float phi = float(index) * 2.39996323;
         float r = sqrt(u);
         vec3 dir = normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(1.0 - u));
         offset = dir * h;
         // an open flat surface is h * cos(angle) away; smoothed and deformed fields report less than the true
         // distance, so only geometry closer than half of that counts as occluding
         open_distance = 0.5 * h * dot(dir, n);
      }
      else if (side < 6)
      {
         // a step to both sides along each axis, then the point itself
         offset[side / 2] = ((side % 2) == 0) ? u_curvature_step : -u_curvature_step;
      }

      float d = map(p + offset);
      if (side < 0)
      {
         float falloff = 1.0 / float(i % OCCLUSION_STEPS + 1);
         occlusion += clamp((open_distance - d) / open_distance, 0.0, 1.0) * falloff;
         weight += falloff;
      }
      else
      {
         curvature += (side < 6) ? d : -6.0 * d;
      }
   }
   return vec2(clamp(1.0 - 2.0 * occlusion / weight, 0.0, 1.0), curvature / (u_curvature_step * u_curvature_step));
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
   // the last round only measures the normal
   for (int step = 0; step <= u_steps; step++)
   {
      bool last = (step == u_steps);
      vec4 surface = bakeNormalAndDistance(p, last ? mesh_normal : n);
      n = surface.xyz;
      p -= last ? vec3(0.0) : n * surface.w;
   }
   surface_normal = n;
   surface_world = p;
   Surface s = mapSurface(p);
   vec2 around = bakeOcclusionAndCurvature(p, n);
#ifdef BAKE_SURFACE_COORDINATES
   // surface check code: the colour holds (around, along, part + 1), the emission (ring, part length)
   vec4 look = vec4(s.color, s.object_id);
   vec4 extra = vec4(s.emission.xy, 0.0, 0.0);
#else
   vec4 look = vec4(s.color, s.roughness);
   vec4 extra = vec4(s.metallic, around.y, 0.0, 0.0);
#endif
#ifdef ISOFORM_GL41
   bake_normal = vec4(n, around.x);
   bake_color = look;
   bake_metallic = extra;
#else
   sample_data[3 * index] = vec4(n, around.x);
   sample_data[3 * index + 1] = look;
   sample_data[3 * index + 2] = extra;
#endif
}
