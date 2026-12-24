// Surface crossings: for each grid edge the surface crosses, finds the exact crossing point with the real distance
// function and the outward normal there. Comes after the generated scene code. World units are millimetres.
// Dual contouring (src/core/dualcontouring.h) fits its vertices to these points and normals, which is what keeps
// sharp edges and corners of the model sharp in the mesh.

// two per edge: the lower end (xyz) with its sampled value (w), then the upper end with its value
layout(std430, binding = 1) readonly buffer CrossingEdges
{
   vec4 edge_data[];
};

#ifdef ISOFORM_GL41
// OpenGL 4.1 has no compute shaders: one point per edge, its outputs captured in order (glportable::capturePoints)
out vec4 crossing_point;
out vec4 crossing_normal;
#else
layout(local_size_x = 64) in;

// two per edge: the crossing point (xyz), then the unit normal (xyz)
layout(std430, binding = 2) writeonly buffer Crossings
{
   vec4 crossing_data[];
};
#endif

uniform int u_count;
uniform int u_steps;          // a uniform, so the compiler keeps the loop and inlines map() only once
uniform float u_normal_step;  // millimetres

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
   vec4 from = edge_data[2 * index];
   vec4 to = edge_data[2 * index + 1];
   // false position between the two samples, kept off the bracket's ends so it always shrinks
   float t_low = 0.0;
   float t_high = 1.0;
   float f_low = from.w;
   float f_high = to.w;
   for (int step = 0; step < u_steps; step++)
   {
      float t = (f_low * t_high - f_high * t_low) / (f_low - f_high);
      t = clamp(t, mix(t_low, t_high, 0.05), mix(t_low, t_high, 0.95));
      float f = map(mix(from.xyz, to.xyz, t));
      if ((f < 0.0) == (f_low < 0.0))
      {
         t_low = t;
         f_low = f;
      }
      else
      {
         t_high = t;
         f_high = f;
      }
   }
   float t = (f_low * t_high - f_high * t_low) / (f_low - f_high);
   vec3 p = mix(from.xyz, to.xyz, t);

   // gradient from four samples on a tetrahedron (iq)
   const vec2 k = vec2(1.0, -1.0);
   float h = u_normal_step;
   vec3 gradient = k.xyy * map(p + k.xyy * h) + k.yyx * map(p + k.yyx * h) + k.yxy * map(p + k.yxy * h) + k.xxx * map(p + k.xxx * h);
   float length_of_gradient = length(gradient);
   vec4 normal = vec4((length_of_gradient > 0.0) ? gradient / length_of_gradient : vec3(0.0), 0.0);
#ifdef ISOFORM_GL41
   crossing_point = vec4(p, 0.0);
   crossing_normal = normal;
#else
   crossing_data[2 * index] = vec4(p, 0.0);
   crossing_data[2 * index + 1] = normal;
#endif
}
