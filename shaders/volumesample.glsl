// Volume sampler: writes map(p) for one z-slab of a regular grid into a buffer, x fastest, then y, then z.
// Comes after the generated scene code. World units are millimetres.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 8) in;

layout(std430, binding = 1) writeonly buffer SampledDistances
{
   float distances[];
};

uniform vec3 u_origin;      // world position of sample (0, 0, 0) of the whole grid
uniform float u_cell_size;  // millimetres between samples
uniform ivec3 u_slab_size;  // samples in this slab
uniform int u_slab_z;       // index of the slab's first z layer in the whole grid

void main()
{
   ivec3 index = ivec3(gl_GlobalInvocationID);
   if (any(greaterThanEqual(index, u_slab_size)))
   {
      return;
   }
   vec3 p = u_origin + vec3(index.x, index.y, index.z + u_slab_z) * u_cell_size;
   distances[index.x + u_slab_size.x * (index.y + u_slab_size.y * index.z)] = map(p);
}
