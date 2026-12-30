// Ray cast: finds where straight lines first meet a scene's surface, for resting objects on each other
// (gpu/raycaster.h). Comes after the generated scene code. World units are millimetres.

// two per ray: where it starts (xyz) and how far it looks (w), then its unit direction (xyz)
layout(std430, binding = 1) readonly buffer Rays
{
   vec4 ray_data[];
};

#ifdef ISOFORM_GL41
// OpenGL 4.1 has no compute shaders: one point per ray, its output captured in order (glportable::capturePoints)
out vec4 ray_hit;
#else
layout(local_size_x = 64) in;

// one per ray: how far along it the surface is (x) and 1 when there is one (y)
layout(std430, binding = 2) writeonly buffer RayHits
{
   vec4 hit_data[];
};
#endif

uniform int u_count;
uniform int u_steps;        // a uniform so the loops are kept
uniform float u_precision;  // millimetres

// the distance along the ray to the first surface. A ray that starts inside something goes back until it is out, so
// the distance is negative then.
vec2 castRay(vec3 origin, vec3 direction, float reach)
{
   float start = map(origin);
   float side = (start < 0.0) ? -1.0 : 1.0;
   float t = 0.0;
   float before = 0.0;
   float d = abs(start);
   for (int i = 0; i < u_steps; i++)
   {
      if (d < u_precision)
      {
         break;
      }
      before = t;
      t += side * d;
      if (abs(t) > reach)
      {
         return vec2(0.0);
      }
      d = side * map(origin + direction * t);
   }
   if (d >= 10.0 * u_precision)
   {
      return vec2(0.0);  // out of steps on the way past something: nothing was met
   }
   if (d < 0.0)
   {
      // a field that is not quite a distance let the last step pass the surface: halve the way back to it
      for (int i = 0; i < 24; i++)
      {
         float middle = 0.5 * (before + t);
         if (side * map(origin + direction * middle) < 0.0)
         {
            t = middle;
         }
         else
         {
            before = middle;
         }
      }
      return vec2(before, 1.0);
   }
   return vec2(t, 1.0);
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
   vec4 ray = ray_data[2 * index];
   vec4 result = vec4(castRay(ray.xyz, ray_data[2 * index + 1].xyz, ray.w), 0.0, 0.0);
#ifdef ISOFORM_GL41
   ray_hit = result;
#else
   hit_data[index] = result;
#endif
}
