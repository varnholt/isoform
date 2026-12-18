// @node chamfer_cyl
// @name ChamferCyl
// @category Extended Primitives
// @order 130
// @param radius float length 10 min=0 label="Radius"
// @param height float length 20 min=0 label="Height"
// @param fillet float length 2 min=0 label="Fillet"
// @create radius(radius) height(height) length(fillet)
float sdf(vec3 p)
{
   // iq's rounded cylinder, pivot at the centre of the base
   float r = min(fillet, min(radius, 0.5 * height));
   vec2 d = vec2(length(p.xy) - radius + r, abs(p.z - 0.5 * height) - 0.5 * height + r);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - r;
}
