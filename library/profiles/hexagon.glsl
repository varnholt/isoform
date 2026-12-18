// @node hexagon
// @name Hexagon
// @category 2D
// @create diameter(flats)
// @param flats float length 20 min=0 label="Width across flats"
// @param rounding float length 0 min=0 label="Corner rounding"
float sdf2d(vec2 p)
{
   // iq's sdHexagon on the hexagon inset by the rounding, then grown back
   vec3 k = vec3(-0.866025404, 0.5, 0.577350269);
   float r = max(0.5 * flats - rounding, 0.0);
   float grow = 0.5 * flats - r;
   vec2 q = abs(p);
   q -= 2.0 * min(dot(k.xy, q), 0.0) * k.xy;
   q -= vec2(clamp(q.x, -k.z * r, k.z * r), r);
   return length(q) * sign(q.y) - grow;
}
