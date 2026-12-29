// @node broken_faces
// @name Broken Faces
// @category Rock
// @icon broken_faces
// @param size float length 24 min=0.1 label="Face size"
// @param depth float scalar 0.3 min=0 max=0.6 label="Depth"
// @param flatten float scalar 0.35 min=0 max=1 label="Flatten curves"
// @param chips float scalar 0.35 min=0 max=1 label="Small chips"
// @param wear float scalar 0 min=0 max=1 label="Worn edges"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Breaks the surface into flat faces with sharp edges, like split stone. It only takes material away. Depth is how far
// a break cuts in, as a part of the face size, so the face size alone fits the look to a pebble or a cliff. Flatten
// takes the curve out of the faces of round shapes: face size divided by the shape's radius makes them quite flat, more
// scoops them hollow like flint. Small chips break the faces once more at a third of the size; worn edges are rounded.

// two sets of faces at different angles, the deeper one counts: that gives faces with uneven outlines
float brokenFacesCut(vec3 p, float flatten, float wear, float seed)
{
   const mat3 turn_a = mat3(0.7373, 0.3994, -0.5449, -0.6285, 0.7008, -0.3375, 0.2470, 0.5913, 0.7677);
   const mat3 turn_b = mat3(0.4619, -0.7912, 0.4008, 0.8683, 0.4959, -0.0217, -0.1816, 0.3580, 0.9159);
   vec2 a = rockFacets(turn_a * p, wear, seed);
   vec2 b = rockFacets(turn_b * p + 7.3, wear, seed + 41.0);
   // the lowest part of the heights cuts nothing and leaves some of the shape's own faces
   float height = max(rockSmoothMax(a.x, b.x, 0.3 * wear) - 0.4, 0.0) / 0.6;
   return height + flatten * 0.5 * a.y;
}

float adjust(float d, vec3 p)
{
   const float chip_size = 0.33;
   const float slope = rock_facets_slope / 0.6;
   // flattening is a length per face size, the cut is scaled by the depth
   float hollow = flatten / max(depth, 0.01);
   float deepest = size * (1.1 * depth + 0.85 * flatten + chips * depth * chip_size * 1.1);
   if (d > deepest)
   {
      return d;
   }
   if (d < -deepest)
   {
      return d + deepest;
   }
   vec3 q = p / size;
   float cut = depth * brokenFacesCut(q, hollow, wear, seed);
   cut += chips * depth * chip_size * brokenFacesCut(q / chip_size, 0.0, wear, seed + 83.0);
   float steepest = 1.0 + depth * slope * (1.0 + chips) + 1.3 * flatten;
   // nothing is added, so the plain distance is always a safe step as well
   return max(d, (d + size * cut) / steepest);
}
