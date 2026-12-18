// @node polygon
// @name Polygon
// @category 2D
// @create radius(radius)
// @param sides float count 6 min=3 max=64 label="Sides"
// @param radius float length 10 min=0 label="Corner radius (circumradius)"
float sdf2d(vec2 p)
{
   // iq's sdRegularPolygon: fold into one sector, then measure to its edge
   float n = max(floor(sides + 0.5), 3.0);
   float an = 3.14159265359 / n;
   vec2 acs = vec2(cos(an), sin(an));
   float bn = mod(atan(p.x, p.y), 2.0 * an) - an;
   vec2 q = length(p) * vec2(cos(bn), abs(sin(bn)));
   q -= radius * acs;
   q.y += clamp(-q.y, 0.0, radius * acs.y);
   return length(q) * sign(q.x);
}
