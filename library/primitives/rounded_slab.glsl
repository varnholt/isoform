// @node rounded_slab
// @name Rounded Plate
// @category Shapes
// @param size vec2 length 40 25 min=0 label="Width / depth"
// @param thickness float length 3 min=0
// @param corner_radius float length 4 min=0
float sdf(vec3 p)
{
   float r = min(corner_radius, 0.5 * min(size.x, size.y));
   vec2 q = abs(p.xy) - 0.5 * size + r;
   float d2 = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
   vec2 w = vec2(d2, abs(p.z) - 0.5 * thickness);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
