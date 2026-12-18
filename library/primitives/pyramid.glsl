// @node pyramid
// @name Pyramid
// @category Standard Primitives
// @order 70
// @param width float length 20 min=0.001 label="Width"
// @param depth float length 20 min=0.001 label="Depth"
// @param height float length 15 min=0.001 label="Height"
// @create base(width, depth) height(height)
float sdf(vec3 p)
{
   // pivot at the centre of the base, as in 3ds Max. The largest distance to the five face planes is
   // exact inside and on the faces and a safe lower bound near edges, which is all raymarching needs.
   vec2 halfBase = 0.5 * vec2(width, depth);
   vec2 a = abs(p.xy);
   vec2 nx = normalize(vec2(height, halfBase.x));
   vec2 ny = normalize(vec2(height, halfBase.y));
   float side_x = dot(vec2(a.x, p.z) - vec2(halfBase.x, 0.0), nx);
   float side_y = dot(vec2(a.y, p.z) - vec2(halfBase.y, 0.0), ny);
   return max(-p.z, max(side_x, side_y));
}
