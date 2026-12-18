// @node slot
// @name Slot
// @category 2D
// @create base(span, width)
// @param span float length 30 min=0 label="Overall length (along X)"
// @param width float length 10 min=0 label="Width"
float sdf2d(vec2 p)
{
   // stadium: distance to the centre segment minus the half width
   float h = max(0.5 * (span - width), 0.0);
   vec2 q = vec2(p.x - clamp(p.x, -h, h), p.y);
   return length(q) - 0.5 * width;
}
