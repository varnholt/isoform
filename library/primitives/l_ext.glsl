// @node l_ext
// @name L-Ext
// @category Extended Primitives
// @order 170
// @param side_length float length 30 min=0 label="Side Length"
// @param front_length float length 30 min=0 label="Front Length"
// @param side_width float length 6 min=0 label="Side Width"
// @param front_width float length 6 min=0 label="Front Width"
// @param height float length 20 min=0 label="Height"
// @create base(front_length, side_length) height(height) length(side_width/front_width)
float l_ext_rect(vec2 p, vec2 lo, vec2 hi)
{
   vec2 d = abs(p - 0.5 * (lo + hi)) - 0.5 * (hi - lo);
   return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}

float sdf(vec3 p)
{
   // an L-shaped wall: the front runs along X, the side along Y, meeting at the -X -Y corner;
   // pivot at the centre of the base of the footprint
   vec2 lo = -0.5 * vec2(front_length, side_length);
   vec2 hi = -lo;
   float front = l_ext_rect(p.xy, lo, vec2(hi.x, lo.y + min(front_width, side_length)));
   float side = l_ext_rect(p.xy, lo, vec2(lo.x + min(side_width, front_length), hi.y));
   vec2 w = vec2(min(front, side), abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
