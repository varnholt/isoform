// @node rock_layers
// @name Rock Layers
// @category Rock
// @icon rock_layers
// @param thickness float length 9 min=0.05 label="Thickness"
// @param depth float scalar 0.35 min=0 max=2 label="Step depth"
// @param broken float scalar 0.6 min=0 max=3 label="Broken blocks"
// @param block_size float scalar 2.5 min=0.5 max=20 label="Block size"
// @param unevenness float scalar 0.5 min=0 max=1 label="Unevenness"
// @param wear float scalar 0.25 min=0 max=1 label="Worn edges"
// @param tilt float angle 8 min=-90 max=90 label="Tilt"
// @param direction float angle 30 min=-180 max=180 label="Tilt direction"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Splits the shape into layers of unequal thickness, like sandstone or slate: some layers stand out, others have worn
// back, and dark joints run between them. It only takes material away. Step depth is how far a layer can sit back.
// Each layer is cracked into blocks, and broken blocks is how deep single blocks have broken off its edge. Depths and
// block size are parts of the thickness, so the thickness alone fits the look to the model's size. Tilt leans the
// layers, unevenness makes them wavy. The Rock Bands mask colours the same layers when it has the same values.

// Distance to one layer's blocks, each broken back by its own amount up to deepest. q is the place along the layer in
// blocks, block the size of one, outside the distance to the layer's surface before it broke.
float rockLayersBlocks(vec2 q, float block, float outside, float deepest, float layer, float seed)
{
   // blocks keep this far from their cell's edge, so the nine cells around p always hold the nearest block
   const float margin = 0.2;
   vec2 cell = floor(q);
   vec2 f = q - cell;
   vec3 blocks[9];
   vec3 nearest = vec3(9.0);
   for (int i = rockLoopStart(q.xyy); i < 9; i++)
   {
      vec2 offset = vec2(float(i % 3), float(i / 3)) - 1.0;
      vec3 random = rockHash(vec3(cell + offset, layer), seed + 5.0);
      // a few blocks have broken off deeply, most only a little
      blocks[i] = vec3(offset + mix(vec2(margin), vec2(1.0 - margin), random.xy) - f, deepest * random.z * random.z * random.z);
      if (dot(blocks[i].xy, blocks[i].xy) < dot(nearest.xy, nearest.xy))
      {
         nearest = blocks[i];
      }
   }
   // the block p lies in, which ends where its neighbour has broken off deeper, and the way to the other blocks
   float own = outside + nearest.z;
   float others = 1000.0;
   for (int i = rockLoopStart(q.xyy); i < 9; i++)
   {
      vec2 between = blocks[i].xy - nearest.xy;
      float gap = length(between);
      if (gap > 0.0001)
      {
         float border = block * dot(0.5 * (blocks[i].xy + nearest.xy), between) / gap;
         float other = outside + blocks[i].z;
         own = max(own, min(-border, other));
         others = min(others, max(border, other));
      }
   }
   // the way to a block outside the nine cells is at least half of how much further away it is than the nearest one
   vec2 edge = min(f, 1.0 - f);
   float beyond = 1.0 + min(edge.x, edge.y) + margin;
   return min(min(own, others), 0.5 * block * (beyond - length(nearest.xy)));
}

float carve(float d, vec3 p, inout float steepness)
{
   // joints between layers close this far below the surface, so nothing shines through
   const float joint_depth = 0.12;
   if (d > (0.5 * depth + 0.7 * broken + 0.1 + joint_depth) * thickness)
   {
      return d;
   }
   // from here on lengths are in layer thicknesses
   float outside = d / thickness;
   vec3 q = p / thickness;
   vec3 axis = rockLayerAxis(tilt, direction);
   float height = rockLayerHeight(p, thickness, axis, unevenness, seed);
   float middle = rockCells(vec3(height), rock_layer_spread, seed).x;
   // two directions along the layers
   vec3 side = normalize(cross(axis, (abs(axis.x) < 0.7) ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0)));
   vec2 along = vec2(dot(q, side), dot(q, cross(axis, side)));
   // thin sheets within each layer: fine lines along the broken edges
   float sheets = 0.05 * (1.0 + rockNoises(vec3(4.0 * height, 0.4 * along), seed + 23.0).x);
   // this layer and the next one on the nearer side
   float bottom = rockLayerStart(middle, seed);
   float top = rockLayerStart(middle + 1.0, seed);
   float side_step = (height - bottom < top - height) ? -1.0 : 1.0;
   float solid = 1000.0;
   for (int k = rockLoopStart(p); k < 2; k++)
   {
      float i = middle + side_step * float(k);
      vec3 layer = rockHash(vec3(i, 3.0, 71.0), seed);
      float slab = max(rockLayerStart(i, seed) - height, height - rockLayerStart(i + 1.0, seed));
      float surface = outside + 0.5 * depth * layer.x * layer.x + sheets;
      surface = rockLayersBlocks(along / block_size + 31.0 * layer.yz, block_size, surface, 0.7 * broken, i, seed);
      // some joints are open, others closed
      float joint = 0.12 * (layer.y - 0.5);
      solid = min(solid, rockSmoothMax(slab + joint, surface, 0.35 * wear));
      solid = min(solid, max(slab - 0.06, surface + joint_depth));
   }
   // the other layers are not computed, so a step must not go further than to them
   float below = height - ((side_step < 0.0) ? rockLayerStart(middle - 1.0, seed) : bottom);
   float above = ((side_step > 0.0) ? rockLayerStart(middle + 2.0, seed) : top) - height;
   solid = min(solid, min(below, above) - 0.06);
   float height_slope = 1.0 + 0.8 * unevenness * rock_noise_slope / 5.0;
   float surface_slope = steepness + 0.05 * rock_noise_slope * (4.0 * height_slope + 0.4);
   steepness = max(height_slope, surface_slope);
   return max(d, thickness * solid);
}
