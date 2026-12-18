// @node triangle
// @name Triangle
// @category 2D
// @create diameter(side)
// @param side float length 20 min=0 label="Side length"
// @param rounding float length 0 min=0 label="Corner rounding"
float sdf2d(vec2 p)
{
   // iq's sdEquilateralTriangle (centred, tip up) on the triangle inset by the rounding
   float k = 1.73205080757;
   float inradius = 0.5 * side / k;
   float r = min(rounding, inradius);
   float h = (inradius - r) * k;
   vec2 q = vec2(abs(p.x) - h, p.y + h / k);
   if (q.x + k * q.y > 0.0)
   {
      q = vec2(q.x - k * q.y, -k * q.x - q.y) / 2.0;
   }
   q.x -= clamp(q.x, -2.0 * h, 0.0);
   return -length(q) * sign(q.y) - r;
}
