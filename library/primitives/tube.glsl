// @node tube
// @name Tube
// @category Standard Primitives
// @order 50
// @param radius1 float length 10 min=0 label="Radius 1"
// @param radius2 float length 8 min=0 label="Radius 2"
// @param height float length 20 min=0 label="Height"
// @create radius(radius1) radius(radius2) height(height)
float sdf(vec3 p)
{
   // either radius may be the outer one, as in 3ds Max; exact: an annulus extruded along Z (iq)
   float outer = max(radius1, radius2);
   float inner = min(radius1, radius2);
   float ring = abs(length(p.xy) - 0.5 * (outer + inner)) - 0.5 * (outer - inner);
   vec2 w = vec2(ring, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
