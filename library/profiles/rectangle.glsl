// @node rectangle
// @name Rectangle
// @category 2D
// @create base(size.x, size.y)
// @param size vec2 length 20 10 min=0 label="Size"
// @param rounding float length 0 min=0 label="Corner rounding"
float sdf2d(vec2 p)
{
   // iq's sdBox (2D) with the corners rounded inside the given size
   float r = min(rounding, 0.5 * min(size.x, size.y));
   vec2 q = abs(p) - 0.5 * size + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
