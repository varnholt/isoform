// @node broken_faces
// @name Broken Faces
// @category Rock
// @icon broken_faces
// @param size float length 30 min=0.1 label="Face size"
// @param depth float scalar 0.14 min=0 max=0.6 label="Depth"
// @param flatten float scalar 0.2 min=0 max=1 label="Flatten curves"
// @param chips float scalar 0.15 min=0 max=1 label="Small chips"
// @param wear float scalar 0 min=0 max=1 label="Worn edges"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Breaks the surface into flat faces with sharp edges, like split stone. It only takes material away. Depth is how far
// a break cuts in, as a part of the face size, so the face size alone fits the look to a pebble or a cliff. Flatten
// takes the curve out of the faces of round shapes: face size divided by the shape's radius makes them quite flat, more
// scoops them hollow like flint. Small chips break the faces once more at a third of the size; worn edges are rounded.

// the lowest part of the random heights cuts nothing and leaves some of the shape's own faces
float brokenFacesCut(float height)
{
   return max(height - 0.4, 0.0) / 0.6;
}

float carve(float d, vec3 p, inout float steepness)
{
   const mat3 turn_a = mat3(0.7373, 0.3994, -0.5449, -0.6285, 0.7008, -0.3375, 0.2470, 0.5913, 0.7677);
   const mat3 turn_b = mat3(0.4619, -0.7912, 0.4008, 0.8683, 0.4959, -0.0217, -0.1816, 0.3580, 0.9159);
   const float chip_size = 0.33;
   const float slope = rock_facets_slope / 0.6;
   if (d > size * (1.1 * depth + 0.85 * flatten + chips * depth * chip_size))
   {
      return d;
   }
   // two sets of faces at different angles, the deeper one counts: that gives faces with uneven outlines
   vec3 q = p / size;
   vec2 sets[3];
   for (int i = rockLoopStart(p); i < 3; i++)
   {
      vec3 place = (i == 0) ? turn_a * q : ((i == 1) ? turn_b * q + 7.3 : turn_b * q.yzx / chip_size);
      sets[i] = rockFacets(place, wear, seed + 41.0 * float(i));
   }
   float cut = depth * brokenFacesCut(rockSmoothMax(sets[0].x, sets[1].x, 0.3 * wear)) + 0.5 * flatten * sets[0].y;
   cut += chips * depth * chip_size * brokenFacesCut(sets[2].x);
   steepness += depth * slope * (1.0 + chips) + 1.3 * flatten;
   return d + size * cut;
}
