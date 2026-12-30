// Stored distance field (see DistanceBake): the scene's distance, sampled once into small bricks near its surfaces and
// a coarse grid elsewhere. Reading it costs the same for any scene, so rays read it while they are far from every
// surface and compute the scene itself only close to one. Comes after the generated scene code, before shading.glsl.
//
// Functions:
//   float bakedDistance(vec3 p)  the stored distance; within about one sample spacing of map(p) near surfaces, and
//                                never above it far from them
//   bool storedMarchDistance(vec3 p, out float d)  far from surfaces: true, with a distance from the store that is
//                                safe to step by; near them false, and map(p) has to be computed
//   float marchDistance(vec3 p)  a distance safe to step by: from the store far from surfaces, map(p) near them
//   bool storeIsCoarse(float hit_tolerance)  true when the picture shows more detail here than the store holds
//   float shadowDistance(vec3 p, bool compute_near, out bool measured, out float slack)  for shadow rays: the store
//                                alone when it is filled, or with compute_near the scene itself near surfaces
//   float occlusionDistance(vec3 p)  for the ambient occlusion: the scene itself (see there)

#define BAKED_DISTANCE

layout(std140, binding = 4) uniform BakedDistanceField
{
   vec4 bake_origin_cell;     // xyz corner of the coarse grid, w millimetres per coarse cell
   ivec4 bake_cells;          // xyz coarse cells, w 1 when the store is filled and may be used
   ivec4 bake_atlas_bricks;   // xyz brick slots along each atlas axis
   vec4 bake_limits;          // x band: closer than this map() is computed; y error: how far a stored value may be off;
                              // z margin: the least distance anywhere outside the coarse grid; w 1 when the
                              // scene goes on outside the grid (ground planes, endless tunnels), where nothing is known
};

layout(binding = 13) uniform sampler3D bake_atlas;    // bricks of 9^3 samples, filtered
layout(binding = 14) uniform isampler3D bake_index;   // per coarse cell: brick slot, or -1 for none
layout(binding = 15) uniform sampler3D bake_coarse;   // per coarse cell without a brick: a bound on the distance in it

const int BAKE_BRICK_SAMPLES = 9;

bool bakeEnabled()
{
   return bake_cells.w != 0;
}

// measured is false where the value is only a bound (a coarse cell without a brick, or outside the grid): safe to
// step by, but it may be far below the distance
float bakedDistance(vec3 p, out bool measured)
{
   measured = false;
   vec3 grid = (p - bake_origin_cell.xyz) / bake_origin_cell.w;
   vec3 size = vec3(bake_cells.xyz);
   if (any(lessThan(grid, vec3(0.0))) || any(greaterThanEqual(grid, size)))
   {
      // every surface lies inside the grid, at least the margin away from its sides
      vec3 outside = max(max(-grid, grid - size), vec3(0.0)) * bake_origin_cell.w;
      return max(length(outside), bake_limits.z);
   }
   ivec3 cell = ivec3(grid);
   int slot = texelFetch(bake_index, cell, 0).r;
   if (slot < 0)
   {
      return texelFetch(bake_coarse, cell, 0).r;
   }
   measured = true;
   ivec3 slot_index = ivec3(slot % bake_atlas_bricks.x, (slot / bake_atlas_bricks.x) % bake_atlas_bricks.y, slot / (bake_atlas_bricks.x * bake_atlas_bricks.y));
   // blended here instead of by the texture unit, whose blend weights have only 8 bits: on a distance field that
   // leaves steps a hundredth of a sample apart, which show as grain in the normals, shadows and occlusion
   vec3 local = min((grid - vec3(cell)) * float(BAKE_BRICK_SAMPLES - 1), vec3(float(BAKE_BRICK_SAMPLES - 1) - 0.0001));
   ivec3 corner = slot_index * BAKE_BRICK_SAMPLES + ivec3(local);
   vec3 f = fract(local);
   float d000 = texelFetch(bake_atlas, corner, 0).r;
   float d100 = texelFetch(bake_atlas, corner + ivec3(1, 0, 0), 0).r;
   float d010 = texelFetch(bake_atlas, corner + ivec3(0, 1, 0), 0).r;
   float d110 = texelFetch(bake_atlas, corner + ivec3(1, 1, 0), 0).r;
   float d001 = texelFetch(bake_atlas, corner + ivec3(0, 0, 1), 0).r;
   float d101 = texelFetch(bake_atlas, corner + ivec3(1, 0, 1), 0).r;
   float d011 = texelFetch(bake_atlas, corner + ivec3(0, 1, 1), 0).r;
   float d111 = texelFetch(bake_atlas, corner + ivec3(1, 1, 1), 0).r;
   float y0 = mix(mix(d000, d100, f.x), mix(d010, d110, f.x), f.y);
   float y1 = mix(mix(d001, d101, f.x), mix(d011, d111, f.x), f.y);
   return mix(y0, y1, f.z);
}

float bakedDistance(vec3 p)
{
   bool measured;
   return bakedDistance(p, measured);
}

bool outsideBake(vec3 p)
{
   vec3 grid = (p - bake_origin_cell.xyz) / bake_origin_cell.w;
   return any(lessThan(grid, vec3(0.0))) || any(greaterThanEqual(grid, vec3(bake_cells.xyz)));
}

bool storedMarchDistance(vec3 p, out float d)
{
   d = 0.0;
   if (!bakeEnabled() || ((bake_limits.w != 0.0) && outsideBake(p)))
   {
      return false;
   }
   float stored = bakedDistance(p);
   if (stored <= bake_limits.x)
   {
      return false;
   }
   d = stored - bake_limits.y;
   return true;
}

float marchDistance(vec3 p)
{
   float d;
   return storedMarchDistance(p, d) ? d : map(p);
}

// A wall thinner than the sample spacing can lie between the samples, and then the store has a hole there. That is too
// small to see when the whole model fills the picture, but not close up, or on a small shape in a large scene.
// hit_tolerance grows with the distance from the eye as a pixel does.
bool storeIsCoarse(float hit_tolerance)
{
   const float visible_spacing = 4.0;
   return bakeEnabled() && (bake_limits.y > visible_spacing * hit_tolerance);
}

// for shadow rays the store alone: a shadow only needs to be about right. As stored, without the safety margin, which
// would darken the penumbra in blotches; measured is false where the value is only a bound (see bakedDistance).
// With compute_near the scene itself is computed close to surfaces, so the store's holes let no light through; slack is
// how much shorter than the distance a step must be then.
float shadowDistance(vec3 p, bool compute_near, out bool measured, out float slack)
{
   measured = true;
   slack = 0.0;
   if (bakeEnabled())
   {
      float stored = bakedDistance(p, measured);
      if (!compute_near)
      {
         return stored;
      }
      if (stored > bake_limits.x)
      {
         slack = measured ? bake_limits.y : 0.0;
         return stored;
      }
      measured = true;
   }
   return map(p);
}

// the ambient occlusion computes the scene itself: its samples lie within a few millimetres of the surface, where the
// store's small error near curved surfaces showed as fine stripes in the shading. It costs about 5-10 % of a frame.
float occlusionDistance(vec3 p)
{
   return map(p);
}
