// Editor viewport: lists the pixels the refinement mask keeps (see RefinementMask), tile by tile, so neighbouring
// places in the list hold neighbouring pixels: their rays take similar paths, which the GPU shades fastest side by
// side. The index image remembers each pixel's place, so the colours of a sample shaded for the list can be put back
// where they belong. Needs a #version line in front.

layout(local_size_x = 8, local_size_y = 8) in;

layout(std430, binding = 2) buffer RefinementList
{
   uint refine_count;
   uint refine_unused[3];
   uint refine_pixels[];  // x in the low 16 bits, y in the high ones
};

layout(binding = 0) uniform usampler2D u_stencil;  // the mask: 1 where marked
layout(r32ui, binding = 0) writeonly uniform uimage2D u_index;

shared uint tile_count;
shared uint tile_first;

void main()
{
   ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
   bool marked = all(lessThan(pixel, textureSize(u_stencil, 0))) && (texelFetch(u_stencil, pixel, 0).r == 1u);
   if (gl_LocalInvocationIndex == 0u)
   {
      tile_count = 0u;
   }
   barrier();
   uint place = 0u;
   if (marked)
   {
      place = atomicAdd(tile_count, 1u);
   }
   barrier();
   if (gl_LocalInvocationIndex == 0u)
   {
      tile_first = atomicAdd(refine_count, tile_count);
   }
   barrier();
   if (marked)
   {
      uint index = tile_first + place;
      refine_pixels[index] = uint(pixel.x) | (uint(pixel.y) << 16);
      imageStore(u_index, pixel, uvec4(index));
   }
}
