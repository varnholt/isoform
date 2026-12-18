// @node c_ext
// @name C-Ext
// @category Extended Primitives
// @order 190
// @param back_length float length 30 min=0 label="Back Length"
// @param side_length float length 30 min=0 label="Side Length"
// @param front_length float length 30 min=0 label="Front Length"
// @param back_width float length 6 min=0 label="Back Width"
// @param side_width float length 6 min=0 label="Side Width"
// @param front_width float length 6 min=0 label="Front Width"
// @param height float length 20 min=0 label="Height"
// @create base(back_length/front_length, side_length) height(height) length(back_width/side_width/front_width)
float c_ext_rect(vec2 p, vec2 lo, vec2 hi)
{
   vec2 d = abs(p - 0.5 * (lo + hi)) - 0.5 * (hi - lo);
   return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}

float sdf(vec3 p)
{
   // a C-shaped wall: back (+Y) and front (-Y) run along X from the side wall at -X;
   // pivot at the centre of the base of the footprint
   vec2 lo = -0.5 * vec2(max(back_length, front_length), side_length);
   vec2 hi = -lo;
   float back = c_ext_rect(p.xy, vec2(lo.x, hi.y - min(back_width, side_length)), vec2(lo.x + back_length, hi.y));
   float front = c_ext_rect(p.xy, lo, vec2(lo.x + front_length, lo.y + min(front_width, side_length)));
   float side = c_ext_rect(p.xy, lo, vec2(lo.x + side_width, hi.y));
   vec2 w = vec2(min(side, min(back, front)), abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
