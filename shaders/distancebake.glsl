// Distance bake: samples map(p) for the stored distance field (see DistanceBake). Comes after the generated scene code.
// World units are millimetres.
//
// u_pass 0, coarse: one sample at the centre of every coarse cell of a slab, into the buffer, x fastest.
// u_pass 1, bricks: one work group per brick; its 9^3 samples run from one corner of a coarse cell to the opposite
// one and go into the brick's slot of the atlas. Neighbouring bricks repeat their shared face, so a lookup stays
// inside one brick and the hardware's trilinear filter never mixes two bricks.

layout(local_size_x = 9, local_size_y = 9, local_size_z = 9) in;

layout(std430, binding = 1) buffer BakeData
{
   float coarse_distances[];  // pass 0
};

layout(std430, binding = 2) readonly buffer BakeBricks
{
   ivec4 bricks[];  // pass 1: xyz the coarse cell, w the atlas slot
};

layout(r16f, binding = 0) writeonly uniform image3D u_atlas;

uniform int u_pass;
uniform vec3 u_origin;          // world position of the coarse grid's corner
uniform float u_cell_size;      // millimetres per coarse cell
uniform ivec3 u_slab_offset;    // pass 0: first cell of this slab
uniform ivec3 u_slab_size;      // pass 0: cells in this slab
uniform int u_first_brick;      // pass 1: index of this dispatch's first brick
uniform ivec3 u_atlas_bricks;   // pass 1: brick slots along each atlas axis

const int BRICK_INTERVALS = 8;

void main()
{
   // one call of map() for both passes: compilers copy the whole scene into the program at every call, and stop at a
   // size limit
   bool coarse = (u_pass == 0);
   ivec3 index = ivec3(gl_GlobalInvocationID);
   if (coarse && any(greaterThanEqual(index, u_slab_size)))
   {
      return;
   }
   ivec4 brick = coarse ? ivec4(0) : bricks[u_first_brick + int(gl_WorkGroupID.x)];
   ivec3 local = ivec3(gl_LocalInvocationID);
   vec3 cell = coarse ? vec3(u_slab_offset + index) + 0.5 : vec3(brick.xyz) + vec3(local) / float(BRICK_INTERVALS);
   float d = map(u_origin + cell * u_cell_size);
   if (coarse)
   {
      coarse_distances[index.x + u_slab_size.x * (index.y + u_slab_size.y * index.z)] = d;
      return;
   }
   int slot = brick.w;
   ivec3 slot_index = ivec3(slot % u_atlas_bricks.x, (slot / u_atlas_bricks.x) % u_atlas_bricks.y, slot / (u_atlas_bricks.x * u_atlas_bricks.y));
   imageStore(u_atlas, slot_index * (BRICK_INTERVALS + 1) + local, vec4(d));
}
