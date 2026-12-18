// @node cross
// @name Cross
// @category 2D
// @create diameter(span)
// @param span float length 30 min=0 label="Overall size (tip to tip)"
// @param bar float length 8 min=0 label="Arm width"
// @param rounding float length 0 min=0 label="Corner rounding"
float sdf2d(vec2 p)
{
   // iq's sdCross on the cross inset by the rounding, then grown back
   float r = min(rounding, 0.5 * min(span, bar));
   vec2 b = vec2(0.5 * max(span, bar) - r, 0.5 * bar - r);
   vec2 q = abs(p);
   q = (q.y > q.x) ? q.yx : q.xy;
   vec2 c = q - b;
   float k = max(c.y, c.x);
   vec2 w = (k > 0.0) ? c : vec2(b.y - q.x, -k);
   return sign(k) * length(max(w, 0.0)) - r;
}
